#include "scenes/CombatScene.h"
#include "core/model/ContentDatabase.h"
#include "scenes/SceneNavigator.h"
#include "ui/AchievementsOverlay.h"
#include "ui/AudioManager.h"
#include "ui/CardAnimEffects.h"
#include "ui/DeckViewerOverlay.h"
#include "ui/RewardOverlay.h"
#include "ui/SpriteAnimator.h"
#include "ui/UiTheme.h"

USING_NS_CC;

namespace spire {

namespace {

std::string heroSlashVfxKey(CharacterClass cls) {
    switch (cls) {
        case CharacterClass::Ironclad:    return "vfx_slash_fire";
        case CharacterClass::Silent:      return "vfx_slash_poison";
        case CharacterClass::Necrobinder: return "vfx_slash_necro";
        case CharacterClass::Regent:      return "vfx_slash_astral";
        case CharacterClass::Defect:      return "vfx_slash_astral";
        case CharacterClass::Fool:        return "vfx_slash_poison";
        case CharacterClass::Lumine:      return "vfx_slash_astral";
    }
    return "vfx_slash_fire";
}

std::string orbSfxForType(OrbType t) {
    switch (t) {
        case OrbType::Lightning: return "defect_lightning";
        case OrbType::Frost:     return "defect_frost";
        case OrbType::Dark:      return "defect_dark";
        case OrbType::Plasma:    return "defect_plasma";
        case OrbType::Glass:     return "defect_frost";
    }
    return "defect_lightning";
}

bool fileExistsCombat(const std::string& path) {
    return FileUtils::getInstance()->isFileExist(path);
}

} // namespace

Scene* CombatScene::createScene() {
    return CombatScene::create();
}

bool CombatScene::init() {
    if (!Scene::init()) return false;

    auto& run = SceneNavigator::instance().run();
    auto* ce = run.combat();
    if (!ce) {
        SceneNavigator::instance().gotoMap();
        return true;
    }

    arenaLayer_ = Node::create();
    addChild(arenaLayer_, 0);

    std::string arenaBgPath = "images/bg/bg_combat.png";
    Color3B arenaBgTint = Color3B::WHITE;
    switch (run.currentActId()) {
        case ActId::Overgrowth:
            if (fileExistsCombat("images/bg/bg_combat_overgrowth.png")) arenaBgPath = "images/bg/bg_combat_overgrowth.png";
            else arenaBgTint = Color3B(236, 240, 226);
            break;
        case ActId::Underdocks:
            if (fileExistsCombat("images/bg/bg_combat_underdocks.png")) arenaBgPath = "images/bg/bg_combat_underdocks.png";
            else arenaBgTint = Color3B(182, 214, 228);
            break;
        case ActId::Hive:
            if (fileExistsCombat("images/bg/bg_combat_hive.png")) arenaBgPath = "images/bg/bg_combat_hive.png";
            else arenaBgTint = Color3B(212, 226, 245);
            break;
        case ActId::Glory:
            if (fileExistsCombat("images/bg/bg_combat_glory.png")) arenaBgPath = "images/bg/bg_combat_glory.png";
            else arenaBgTint = Color3B(215, 194, 246);
            break;
    }
    auto* bg = UiTheme::makeSpriteOrFallback(arenaBgPath, Size(1280, 720), Color4B(18, 22, 34, 255));
    bg->setPosition(Vec2(640.0f, 360.0f));
    bg->setColor(arenaBgTint);
    arenaLayer_->addChild(bg, 0);

    AudioManager::instance().onSceneEntered(RunPhase::InCombat, run.currentActId(), ce->isElite(), ce->isBoss());

    hudBar_ = TopHudBar::create(run);
    hudBar_->setOnDeckClicked([this, &run]() {
        if (tooltip_) tooltip_->hide();
        auto* ov = DeckViewerOverlay::create("当前牌组", run.localDeck());
        ov->setName("modal_overlay");
        addChild(ov, 40);
    });
    hudBar_->setOnPotionUseRequested([this](int slot) {
        onPotionSlotClicked(slot);
    });
    hudBar_->setOnPotionDiscarded([this]() {
        if (auto* ov = dynamic_cast<RewardOverlay*>(getChildByName("modal_overlay"))) {
            ov->refresh();
        }
    });
    addChild(hudBar_, 25);

    const PlayerId localId = run.localPlayerId();
    const Player& localP = run.localPlayer();
    heroNodes_.clear();
    heroReadyLabels_.clear();

    heroNode_ = CombatantNode::createHero(localP);
    heroNode_->setPosition(Vec2(run.isMultiplayer() ? 310.0f : 275.0f, 255.0f));
    arenaLayer_->addChild(heroNode_, 6);
    heroNodes_.push_back({localId, heroNode_});

    if (run.isMultiplayer()) {
        auto makeReadyPill = [&](const Vec2& pos, float fontSize) -> Label* {
            auto* rLbl = UiTheme::makeLabel("", fontSize, theme::kGreenText);
            rLbl->enableOutline(Color4B(8, 10, 14, 240), 2);
            rLbl->setPosition(pos);
            arenaLayer_->addChild(rLbl, 10);
            return rLbl;
        };

        heroReadyLabels_.push_back({localId, makeReadyPill(heroNode_->getPosition() + Vec2(0.0f, 224.0f), 14.0f)});

        static const Vec2 kAllySlots[3] = {
            Vec2(142.0f, 385.0f),
            Vec2(246.0f, 468.0f),
            Vec2(396.0f, 430.0f)
        };
        int aIdx = 0;
        for (Player* p : ce->party()) {
            if (!p || p->uid == localId || aIdx >= 3) continue;
            auto* an = CombatantNode::createHero(*p);
            an->setScale(0.76f);
            an->setPosition(kAllySlots[aIdx++]);
            arenaLayer_->addChild(an, 4);
            heroNodes_.push_back({p->uid, an});

            heroReadyLabels_.push_back({p->uid, makeReadyPill(an->getPosition() + Vec2(0.0f, 178.0f), 13.0f)});
        }

        partyStatusBar_ = Node::create();
        partyStatusBar_->setPosition(Vec2(640.0f, 642.0f));
        addChild(partyStatusBar_, 24);
    }

    rebuildMonsters();

    // Multi-layered Rotating Energy Orb (themed per character)
    std::string orbPrefix = "images/ui/energy_orb_ironclad";
    Color3B glowCol(255, 152, 56);
    if (localP.characterClass == CharacterClass::Silent) {
        orbPrefix = "images/ui/energy_orb_silent";
        glowCol = Color3B(92, 245, 164);
    } else if (localP.characterClass == CharacterClass::Necrobinder) {
        orbPrefix = "images/ui/energy_orb_necro";
        glowCol = Color3B(188, 120, 255);
    } else if (localP.characterClass == CharacterClass::Regent) {
        orbPrefix = "images/ui/energy_orb_regent";
        glowCol = Color3B(108, 210, 255);
    } else if (localP.characterClass == CharacterClass::Defect) {
        orbPrefix = fileExistsCombat("images/ui/energy_orb_defect_bg.png")
                        ? "images/ui/energy_orb_defect"
                        : "images/ui/energy_orb_regent";
        glowCol = Color3B(88, 232, 255);
    } else if (localP.characterClass == CharacterClass::Fool) {
        orbPrefix = fileExistsCombat("images/ui/energy_orb_fool_bg.png")
                        ? "images/ui/energy_orb_fool"
                        : "images/ui/energy_orb_silent";
        glowCol = Color3B(255, 208, 96);
    } else if (localP.characterClass == CharacterClass::Lumine) {
        orbPrefix = fileExistsCombat("images/ui/energy_orb_lumine_bg.png")
                        ? "images/ui/energy_orb_lumine"
                        : "images/ui/energy_orb_regent";
        glowCol = Color3B(188, 228, 255);
    }

    energyOrbRoot_ = Node::create();
    energyOrbRoot_->setPosition(Vec2(96.0f, 212.0f));
    addChild(energyOrbRoot_, 15);

    energyGlow_ = UiTheme::makeSpriteOrFallback("images/ui/energy_orb_glow.png", Size(132, 132), Color4B(255, 165, 65, 160));
    energyGlow_->setColor(glowCol);
    energyGlow_->runAction(RepeatForever::create(Sequence::create(
        Spawn::create(ScaleTo::create(1.25f, 1.08f), FadeTo::create(1.25f, 220), nullptr),
        Spawn::create(ScaleTo::create(1.25f, 0.96f), FadeTo::create(1.25f, 145), nullptr),
        nullptr)));
    energyOrbRoot_->addChild(energyGlow_, 0);

    energyBg_ = UiTheme::makeSpriteOrFallback(orbPrefix + "_bg.png", Size(112, 112), Color4B(200, 120, 40, 255));
    energyOrbRoot_->addChild(energyBg_, 1);

    energySwirl_ = UiTheme::makeSpriteOrFallback(orbPrefix + "_swirl.png", Size(112, 112), Color4B(255, 220, 140, 180));
    energySwirl_->runAction(RepeatForever::create(RotateBy::create(14.0f, 360.0f)));
    energyOrbRoot_->addChild(energySwirl_, 2);

    energySwirl2_ = UiTheme::makeSpriteOrFallback(orbPrefix + "_swirl.png", Size(112, 112), Color4B(255, 235, 170, 140));
    energySwirl2_->setScale(0.80f);
    energySwirl2_->setOpacity(145);
    energySwirl2_->runAction(RepeatForever::create(RotateBy::create(22.0f, -360.0f)));
    energyOrbRoot_->addChild(energySwirl2_, 3);

    energyRing_ = UiTheme::makeSpriteOrFallback(orbPrefix + "_ring.png", Size(112, 112), Color4B(240, 200, 120, 255));
    energyOrbRoot_->addChild(energyRing_, 4);

    energyLabel_ = UiTheme::makeLabel("3/3", 30.0f, Color3B::WHITE);
    energyLabel_->setPosition(Vec2::ZERO);
    energyOrbRoot_->addChild(energyLabel_, 5);
    lastEnergy_ = localP.energy;
    updateEnergyOrbVisual(localP.energy, localP.maxEnergy);

    // Regent Star Counter HUD above energy orb
    starHudRoot_ = Node::create();
    starHudRoot_->setPosition(Vec2(96.0f, 292.0f));
    auto* starBg = UiTheme::makeSpriteOrFallback("images/ui/ui_star_orb_bg.png", Size(96, 96), Color4B(24, 52, 112, 255));
    starBg->setScale(0.70f);
    starHudRoot_->addChild(starBg, 0);
    auto* starSwirl = UiTheme::makeSpriteOrFallback("images/ui/ui_star_orb_swirl.png", Size(96, 96), Color4B(110, 210, 255, 210));
    starSwirl->setScale(0.66f);
    starSwirl->runAction(RepeatForever::create(RotateBy::create(12.0f, 360.0f)));
    starHudRoot_->addChild(starSwirl, 1);
    starLabel_ = UiTheme::makeLabel("0", 22.0f, Color3B(236, 248, 255));
    starHudRoot_->addChild(starLabel_, 2);
    starHudRoot_->setVisible(false);
    addChild(starHudRoot_, 16);

    // Necrobinder Osty Summon Companion Widget in front of Hero
    ostyRoot_ = Node::create();
    ostyRoot_->setPosition(Vec2(416.0f, 252.0f));
    if (const auto* ostyAnim = SpriteAnimLibrary::instance().findActor("summon_osty")) {
        if (auto* fr = SpriteAnimLibrary::instance().buildIdleFrame(*ostyAnim)) {
            ostySprite_ = Sprite::createWithSpriteFrame(fr);
            ostySprite_->setScale(0.84f * (152.0f / std::max(100.0f, ostyAnim->frameH)));
            if (auto* idleAct = SpriteAnimLibrary::instance().buildClipAction(*ostyAnim, "idle", 1.0f)) {
                ostySprite_->runAction(RepeatForever::create(idleAct));
            }
        }
    }
    if (!ostySprite_) {
        ostySprite_ = UiTheme::makeSpriteOrFallback("images/sprites/summon_osty.png", Size(150, 170), Color4B(180, 160, 220, 255));
        ostySprite_->setScale(0.84f);
        ostySprite_->runAction(RepeatForever::create(Sequence::create(
            MoveBy::create(1.2f, Vec2(0.0f, 6.0f)),
            MoveBy::create(1.2f, Vec2(0.0f, -6.0f)),
            nullptr)));
    }
    ostySprite_->setAnchorPoint(Vec2(0.5f, 0.0f));
    ostySprite_->setPosition(Vec2(0.0f, 16.0f));
    ostyRoot_->addChild(ostySprite_, 1);
    auto* ostyName = UiTheme::makeLabel("奥斯蒂", 14.0f, Color3B(212, 180, 255));
    ostyName->setPosition(Vec2(0.0f, 4.0f));
    ostyRoot_->addChild(ostyName, 2);
    auto* ostyHpBg = UiTheme::makeSpriteOrFallback("images/ui/hp_bar_bg.png", Size(360, 52), Color4B(24, 22, 28, 240));
    ostyHpBg->setScale(0.32f, 0.42f);
    ostyHpBg->setPosition(Vec2(0.0f, -16.0f));
    ostyRoot_->addChild(ostyHpBg, 2);
    auto* ostyFillSpr = UiTheme::makeSpriteOrFallback("images/ui/hp_bar_fill.png", Size(328, 32), Color4B(162, 108, 245, 245));
    ostyFillSpr->setColor(Color3B(168, 128, 255));
    ostyHpBar_ = ProgressTimer::create(ostyFillSpr);
    ostyHpBar_->setType(ProgressTimer::Type::BAR);
    ostyHpBar_->setMidpoint(Vec2(0.0f, 0.5f));
    ostyHpBar_->setBarChangeRate(Vec2(1.0f, 0.0f));
    ostyHpBar_->setScale(0.32f, 0.42f);
    ostyHpBar_->setPosition(Vec2(0.0f, -16.0f));
    ostyRoot_->addChild(ostyHpBar_, 3);
    ostyHpLabel_ = UiTheme::makeLabel("10/10", 12.5f, theme::kCreamText);
    ostyHpLabel_->setPosition(Vec2(0.0f, -16.0f));
    ostyRoot_->addChild(ostyHpLabel_, 4);
    ostyRoot_->setVisible(false);
    arenaLayer_->addChild(ostyRoot_, 6);

    // End Turn Button
    endTurnBtn_ = UiTheme::makeButton("结束回合", Size(192.0f, 52.0f), [this]() {
        auto& runRef = SceneNavigator::instance().run();
        auto* engine = runRef.combat();
        const PlayerId myId = runRef.localPlayerId();
        if (!engine || engine->isCombatOver() || engine->hasPendingCardChoice(myId)) return;
        const bool canToggle = engine->phase() == CombatPhase::PlayerInput ||
                               (runRef.isMultiplayer() && engine->phase() == CombatPhase::WaitingForCardChoice);
        if (!canToggle) return;
        cancelSelection();
        if (runRef.isMultiplayer()) {
            if (engine->isPlayerTurnForcedEnded(myId)) return;
            GameCommand cmd;
            cmd.type = CommandType::SetTurnReady;
            cmd.readyFlag = !engine->isPlayerTurnReady(myId);
            SceneNavigator::instance().submitGameCommand(cmd);
        } else {
            if (engine->phase() == CombatPhase::PlayerInput && !engine->actions().isIdle()) {
                engine->flushActions();
            }
            engine->endPlayerTurn();
        }
    }, false, 17.5f);
    endTurnBtn_->setPosition(Vec2(1162.0f, 210.0f));
    addChild(endTurnBtn_, 15);

    turnHintLabel_ = UiTheme::makeLabel("", 15.0f, theme::kGoldText);
    turnHintLabel_->setPosition(Vec2(640.0f, run.isMultiplayer() ? 606.0f : 642.0f));
    addChild(turnHintLabel_, 16);

    cancelTargetBtn_ = UiTheme::makeButton("取消选择", Size(148.0f, 44.0f), [this]() {
        cancelSelection();
    }, false, 16.5f);
    cancelTargetBtn_->setPosition(Vec2(1166.0f, 272.0f));
    cancelTargetBtn_->setVisible(false);
    addChild(cancelTargetBtn_, 17);

    // Draw / Discard / Exhaust pile buttons
    auto makePileBtn = [&](const std::string& tex, const Vec2& pos, const std::string& title, auto getter, ui::Button*& outBtn) {
        auto* btn = ui::Button::create(tex, tex);
        btn->setPosition(pos);
        btn->setScale(0.95f);
        addChild(btn, 15);
        outBtn = btn;
        auto* cnt = UiTheme::makeLabel("0", 18.0f, theme::kCreamText);
        cnt->setPosition(pos + Vec2(16.0f, -18.0f));
        addChild(cnt, 16);
        btn->addClickEventListener([this, title, getter](Ref*) {
            auto* engine = SceneNavigator::instance().run().combat();
            if (engine) {
                if (tooltip_) tooltip_->hide();
                auto* ov = DeckViewerOverlay::create(title, getter(*engine));
                ov->setName("modal_overlay");
                addChild(ov, 40);
            }
        });
        return cnt;
    };

    drawCountLabel_ = makePileBtn("images/ui/pile_draw.png", Vec2(64.0f, 72.0f), "抽牌堆",
                                  [](const CombatEngine& e) { return e.drawPileOf(SceneNavigator::instance().run().localPlayerId()); }, drawPileBtn_);
    discardCountLabel_ = makePileBtn("images/ui/pile_discard.png", Vec2(1216.0f, 72.0f), "弃牌堆",
                                     [](const CombatEngine& e) { return e.discardPileOf(SceneNavigator::instance().run().localPlayerId()); }, discardPileBtn_);
    exhaustCountLabel_ = makePileBtn("images/ui/pile_exhaust.png", Vec2(1216.0f, 142.0f), "消耗堆",
                                     [](const CombatEngine& e) { return e.exhaustPileOf(SceneNavigator::instance().run().localPlayerId()); }, exhaustPileBtn_);

    handView_ = HandView::create();
    handView_->setPileWorldPositions(Vec2(64.0f, 72.0f), Vec2(1216.0f, 72.0f), Vec2(1216.0f, 142.0f));
    handView_->setFastMode(SceneNavigator::instance().settings().fastMode);
    addChild(handView_, 18);

    arrow_ = TargetingArrow::create();
    addChild(arrow_, 22);

    vfxLayer_ = Node::create();
    addChild(vfxLayer_, 24);

    handView_->setOnCardDepartedZone([this](CardZone src) {
        if (!vfxLayer_) return;
        if (src == CardZone::DrawPile) {
            CardAnimEffects::playPilePulse(drawPileBtn_, vfxLayer_, Vec2(64.0f, 72.0f), Color4F(0.45f, 0.85f, 1.0f, 0.72f));
        } else if (src == CardZone::DiscardPile) {
            CardAnimEffects::playPilePulse(discardPileBtn_, vfxLayer_, Vec2(1216.0f, 72.0f), Color4F(0.95f, 0.75f, 0.32f, 0.75f));
        }
    });

    tooltip_ = CombatTooltip::create();
    addChild(tooltip_, 35);

    if (run.isMultiplayer()) {
        SceneNavigator::instance().clearCoopVisualEvents();
        lastObservedStateVersion_ = run.stateVersion();
        lastObservedNoticeSeq_ = SceneNavigator::instance().coopNoticeSeq();
    } else {
        subscribeEvents();
    }

    // Unified Touch + Primary Pointer interaction (works identically on mobile touch and desktop left-click)
    auto* touchListener = EventListenerTouchOneByOne::create();
    touchListener->setSwallowTouches(false);

    touchListener->onTouchBegan = [this](Touch* t, Event*) -> bool {
        if (hasBlockingOverlay()) return false;
        auto& runRef = SceneNavigator::instance().run();
        auto* engine = runRef.combat();
        if (!engine || engine->isCombatOver()) return false;
        const Vec2 pos = t->getLocation();
        if (pos.y >= 664.0f) return false; // let TopHudBar handle HUD buttons
        if (runRef.isMultiplayer() && isCoopVisualPlaybackBusy()) {
            spawnRejectHint(Vec2(640.0f, 360.0f), "正在结算动画，请稍候...");
            return true;
        }

        suppressCardHoverOnRelease_ = false;

        // 1. Completing a potion throw on a target monster
        if (pendingPotionSlot_ >= 0) {
            if (auto* mn = hitTestMonster(pos)) {
                auto& runRef = SceneNavigator::instance().run();
                if (runRef.isMultiplayer()) {
                    GameCommand cmd;
                    cmd.type = CommandType::UsePotion;
                    cmd.slotIndex = pendingPotionSlot_;
                    cmd.targetMonster = mn->monsterUid();
                    SceneNavigator::instance().submitGameCommand(cmd);
                } else {
                    engine->usePotion(pendingPotionSlot_, mn->monsterUid());
                }
            }
            cancelSelection();
            return true;
        }

        // 2. Completing a tap-selected single-target card on a monster or ally
        if (activeCardUid_.isValid() && !draggingCard_) {
            const PlayerId myId = SceneNavigator::instance().run().localPlayerId();
            const Player& myP = SceneNavigator::instance().run().localPlayer();
            const CardInstance* selCard = engine->findCardInHand(myId, activeCardUid_);
            const TargetType selTarget = selCard ? engine->effectiveCardTargetFor(myP, *selCard) : TargetType::None;
            if (selTarget == TargetType::SingleEnemy) {
                if (auto* mn = hitTestMonster(pos)) {
                    const CardInstanceId uid = activeCardUid_;
                    const MonsterInstanceId target = mn->monsterUid();
                    tryPlayCard(uid, target);
                    cancelSelection();
                    return true;
                }
            } else if (selTarget == TargetType::SingleAlly) {
                if (auto* an = hitTestAlly(pos)) {
                    PlayerId allyId = myId;
                    for (const auto& pr : heroNodes_) {
                        if (pr.second == an) { allyId = pr.first; break; }
                    }
                    tryPlayCard(activeCardUid_, MonsterInstanceId::invalid(), allyId);
                    cancelSelection();
                    return true;
                }
            }
#if (CC_TARGET_PLATFORM == CC_PLATFORM_ANDROID) || (CC_TARGET_PLATFORM == CC_PLATFORM_IOS)
            // Mobile tap-to-play: if a Self/AllEnemies card is previewed and player taps empty arena above hand
            if ((selTarget == TargetType::Self || selTarget == TargetType::AllEnemies || selTarget == TargetType::AllAllies) &&
                pos.y > 235.0f && pos.x < 1070.0f && !hitTestMonster(pos) && !hitTestAlly(pos)) {
                tryPlayCard(activeCardUid_, MonsterInstanceId::invalid());
                cancelSelection();
                return true;
            }
#endif
        }

        // 3. Touching a card in hand
        if (auto* cn = handView_->hitTestCard(pos)) {
            const PlayerId myId = SceneNavigator::instance().run().localPlayerId();
            const Player& myP = SceneNavigator::instance().run().localPlayer();
            if (hudBar_) hudBar_->hidePotionPopup();
            inspectedMonsterUid_ = MonsterInstanceId::invalid();
            inspectedHeroId_ = PlayerId::invalid();

            if (!cn->isPlayable()) {
                cn->playRejectAnimation();
                handView_->setHoveredCard(cn->cardUid());
                std::string reason;
                engine->canSelectCardAs(myId, cn->cardUid(), &reason);
                if (reason.empty()) reason = "当前无法打出！";
                if (const CardInstance* c = engine->findCardInHand(myId, cn->cardUid())) {
                    const int effCost = engine->effectiveCardCostFor(myP, *c);
                    if (c->isPlayableType() && !c->isXCost() && myP.energy < effCost &&
                        !engine->isRestrictedByRinging(myId) && !engine->isRestrictedByVelvetChoker(myId)) {
                        playEnergyRejectPulse();
                    }
                }
                turnHintLabel_->setString(reason);
                turnHintLabel_->setColor(theme::kRedText);
                AudioManager::instance().playSfx("ui_error");
                const Vec2 cardWorld = cn->getParent() ? cn->getParent()->convertToWorldSpace(cn->getPosition()) : pos;
                spawnRejectHint(cardWorld + Vec2(0.0f, 118.0f), reason);
                return true;
            }

            const bool wasPreviewedSame = (tappedPreviewCardUid_ == cn->cardUid());
            suppressCardHoverOnRelease_ = wasPreviewedSame;
            activeCardUid_ = cn->cardUid();
            draggingCard_ = true;
            dragStartPos_ = pos;
            handView_->setSelectedCard(activeCardUid_);
            cn->playSelectPulse();
            if (cancelTargetBtn_) cancelTargetBtn_->setVisible(true);
            refreshMonsterTargetHighlights();
            if (tooltip_) tooltip_->hide();
            return true;
        }

        // 4. Tapping a monster or hero/teammate toggles pinned status tooltip (essential for touch screens)
        if (!activeCardUid_.isValid() && pendingPotionSlot_ < 0) {
            if (auto* mn = hitTestMonster(pos)) {
                const MonsterInstanceId mid = mn->monsterUid();
                if (inspectedMonsterUid_ == mid) {
                    inspectedMonsterUid_ = MonsterInstanceId::invalid();
                } else {
                    inspectedMonsterUid_ = mid;
                    inspectedHeroId_ = PlayerId::invalid();
                }
                if (hudBar_) hudBar_->hidePotionPopup();
                refreshHoverTooltip();
                return true;
            }
            if (auto* hn = hitTestAlly(pos)) {
                PlayerId hitPid = SceneNavigator::instance().run().localPlayerId();
                for (const auto& pr : heroNodes_) {
                    if (pr.second == hn) { hitPid = pr.first; break; }
                }
                if (inspectedHeroId_ == hitPid) {
                    inspectedHeroId_ = PlayerId::invalid();
                } else {
                    inspectedHeroId_ = hitPid;
                    inspectedMonsterUid_ = MonsterInstanceId::invalid();
                }
                if (hudBar_) hudBar_->hidePotionPopup();
                refreshHoverTooltip();
                return true;
            }
        }

        // 5. Empty arena tap cancels selections & closes tooltips
        inspectedMonsterUid_ = MonsterInstanceId::invalid();
        inspectedHeroId_ = PlayerId::invalid();
        cancelSelection();
        return false;
    };

    touchListener->onTouchMoved = [this](Touch* t, Event*) {
        if (hasBlockingOverlay() || !draggingCard_ || !activeCardUid_.isValid()) return;
        auto* engine = SceneNavigator::instance().run().combat();
        if (!engine || engine->isCombatOver()) return;
        const Vec2 pos = t->getLocation();

        auto* mNode = hitTestMonster(pos);
        const MonsterInstanceId newHoveredMonster = mNode ? mNode->monsterUid() : MonsterInstanceId::invalid();
        if (newHoveredMonster != hoveredMonsterUid_) {
            hoveredMonsterUid_ = newHoveredMonster;
            handView_->syncWithEngine(*engine, engine->findMonster(hoveredMonsterUid_),
                                      SceneNavigator::instance().run().localPlayerId());
        }
        refreshMonsterTargetHighlights();

        const PlayerId myId = SceneNavigator::instance().run().localPlayerId();
        const Player& myP = SceneNavigator::instance().run().localPlayer();
        const CardInstance* c = engine->findCardInHand(myId, activeCardUid_);
        const TargetType ttype = c ? engine->effectiveCardTargetFor(myP, *c) : TargetType::None;
        if (c && (ttype == TargetType::SingleEnemy || ttype == TargetType::SingleAlly)) {
            if (auto* cn = handView_->findCardNode(activeCardUid_)) {
                const Vec2 cardOrigin = cn->getParent()->convertToWorldSpace(cn->getPosition()) + Vec2(0.0f, 55.0f);
                const bool targetOk = (ttype == TargetType::SingleEnemy) ? hoveredMonsterUid_.isValid() : (hitTestAlly(pos) != nullptr);
                arrow_->show(cardOrigin, pos, targetOk);
            }
        } else {
            arrow_->hide();
#if (CC_TARGET_PLATFORM == CC_PLATFORM_ANDROID) || (CC_TARGET_PLATFORM == CC_PLATFORM_IOS)
            const Vec2 fingerOffset(0.0f, 44.0f);
#else
            const Vec2 fingerOffset = Vec2::ZERO;
#endif
            handView_->setDraggedCard(activeCardUid_, pos + fingerOffset);
        }
    };

    auto finishCardTouch = [this](Touch* t) {
        if (hasBlockingOverlay()) {
            cancelSelection();
            return;
        }
        auto* engine = SceneNavigator::instance().run().combat();
        if (!engine || !draggingCard_ || !activeCardUid_.isValid()) return;

        const Vec2 pos = t->getLocation();
        const float dragDist = pos.distance(dragStartPos_);
        const bool wasSecondTap = suppressCardHoverOnRelease_;
        suppressCardHoverOnRelease_ = false;
        draggingCard_ = false;
        handView_->clearDrag();
        arrow_->hide();

        const PlayerId myId = SceneNavigator::instance().run().localPlayerId();
        const Player& myP = SceneNavigator::instance().run().localPlayer();
        const CardInstance* c = engine->findCardInHand(myId, activeCardUid_);
        if (!c || !c->def()) {
            cancelSelection();
            return;
        }

        const TargetType effTarget = engine->effectiveCardTargetFor(myP, *c);
        if (effTarget == TargetType::SingleEnemy) {
            if (auto* mn = hitTestMonster(pos)) {
                const CardInstanceId uid = activeCardUid_;
                const MonsterInstanceId target = mn->monsterUid();
                tryPlayCard(uid, target);
                cancelSelection();
            } else if (dragDist < 22.0f) {
                // Keep card selected in tap-to-target mode
                tappedPreviewCardUid_ = activeCardUid_;
                handView_->setSelectedCard(activeCardUid_);
                if (cancelTargetBtn_) cancelTargetBtn_->setVisible(true);
                turnHintLabel_->setString("点击目标敌人打出（点空白或取消返回）");
                turnHintLabel_->setColor(theme::kGoldText);
                refreshMonsterTargetHighlights();
            } else {
                cancelSelection();
            }
        } else if (effTarget == TargetType::SingleAlly) {
            if (auto* an = hitTestAlly(pos)) {
                PlayerId allyId = myId;
                for (const auto& pr : heroNodes_) {
                    if (pr.second == an) { allyId = pr.first; break; }
                }
                tryPlayCard(activeCardUid_, MonsterInstanceId::invalid(), allyId);
                cancelSelection();
            } else if (pos.y > 235.0f) {
                tryPlayCard(activeCardUid_, MonsterInstanceId::invalid(), myId);
                cancelSelection();
            } else if (dragDist < 22.0f) {
                if (SceneNavigator::instance().run().isMultiplayer()) {
                    tappedPreviewCardUid_ = activeCardUid_;
                    handView_->setSelectedCard(activeCardUid_);
                    if (cancelTargetBtn_) cancelTargetBtn_->setVisible(true);
                    turnHintLabel_->setString("点击目标队友或自己打出");
                    turnHintLabel_->setColor(theme::kGoldText);
                } else {
#if (CC_TARGET_PLATFORM == CC_PLATFORM_ANDROID) || (CC_TARGET_PLATFORM == CC_PLATFORM_IOS)
                    if (wasSecondTap) {
                        tryPlayCard(activeCardUid_, MonsterInstanceId::invalid(), myId);
                        cancelSelection();
                    } else {
                        tappedPreviewCardUid_ = activeCardUid_;
                        handView_->setSelectedCard(activeCardUid_);
                        if (cancelTargetBtn_) cancelTargetBtn_->setVisible(true);
                        turnHintLabel_->setString("再次点击或上滑打出此牌");
                        turnHintLabel_->setColor(theme::kGoldText);
                    }
#else
                    tryPlayCard(activeCardUid_, MonsterInstanceId::invalid(), myId);
                    cancelSelection();
#endif
                }
            } else {
                cancelSelection();
            }
        } else {
            // Self / AllEnemies / AllAllies
            if (pos.y > 235.0f) {
                tryPlayCard(activeCardUid_, MonsterInstanceId::invalid());
                cancelSelection();
            } else if (dragDist < 22.0f) {
#if (CC_TARGET_PLATFORM == CC_PLATFORM_ANDROID) || (CC_TARGET_PLATFORM == CC_PLATFORM_IOS)
                if (wasSecondTap) {
                    tryPlayCard(activeCardUid_, MonsterInstanceId::invalid());
                    cancelSelection();
                } else {
                    tappedPreviewCardUid_ = activeCardUid_;
                    handView_->setSelectedCard(activeCardUid_);
                    if (cancelTargetBtn_) cancelTargetBtn_->setVisible(true);
                    turnHintLabel_->setString("再次点击或上滑打出此牌");
                    turnHintLabel_->setColor(theme::kGoldText);
                }
#else
                tryPlayCard(activeCardUid_, MonsterInstanceId::invalid());
                cancelSelection();
#endif
            } else {
                cancelSelection();
            }
        }
        (void)wasSecondTap;
    };

    touchListener->onTouchEnded = [finishCardTouch](Touch* t, Event*) {
        finishCardTouch(t);
    };
    touchListener->onTouchCancelled = [this](Touch*, Event*) {
        cancelSelection();
    };
    _eventDispatcher->addEventListenerWithSceneGraphPriority(touchListener, this);

#if (CC_TARGET_PLATFORM == CC_PLATFORM_WIN32) || (CC_TARGET_PLATFORM == CC_PLATFORM_MAC) || (CC_TARGET_PLATFORM == CC_PLATFORM_LINUX)
    // Desktop-only mouse enhancements: hover preview, targeting arrow follow, right-click cancel, scroll wheel
    auto* mouse = EventListenerMouse::create();
    mouse->onMouseMove = [this](EventMouse* e) {
        if (hasBlockingOverlay()) {
            if (tooltip_) tooltip_->hide();
            for (auto* mn : monsterNodes_) mn->setTargetedHighlight(false);
            return;
        }
        auto* engine = SceneNavigator::instance().run().combat();
        if (!engine || engine->isCombatOver()) {
            if (tooltip_) tooltip_->hide();
            for (auto* mn : monsterNodes_) mn->setTargetedHighlight(false);
            return;
        }
        const Vec2 pos = e->getLocationInView();

        hoveredHeroId_ = PlayerId::invalid();
        if (auto* hn = hitTestAlly(pos)) {
            for (const auto& pr : heroNodes_) {
                if (pr.second == hn) { hoveredHeroId_ = pr.first; break; }
            }
        }
        auto* mNode = hitTestMonster(pos);
        const MonsterInstanceId newHoveredMonster = mNode ? mNode->monsterUid() : MonsterInstanceId::invalid();
        if (newHoveredMonster != hoveredMonsterUid_) {
            hoveredMonsterUid_ = newHoveredMonster;
            if (activeCardUid_.isValid()) {
                handView_->syncWithEngine(*engine, engine->findMonster(hoveredMonsterUid_),
                                          SceneNavigator::instance().run().localPlayerId());
            }
        }
        refreshMonsterTargetHighlights();
        refreshHoverTooltip();

        const PlayerId myId = SceneNavigator::instance().run().localPlayerId();
        const Player& myP = SceneNavigator::instance().run().localPlayer();
        if (!draggingCard_ && activeCardUid_.isValid()) {
            const CardInstance* c = engine->findCardInHand(myId, activeCardUid_);
            const TargetType ttype = c ? engine->effectiveCardTargetFor(myP, *c) : TargetType::None;
            if (c && (ttype == TargetType::SingleEnemy || ttype == TargetType::SingleAlly)) {
                if (auto* cn = handView_->findCardNode(activeCardUid_)) {
                    const Vec2 cardOrigin = cn->getParent()->convertToWorldSpace(cn->getPosition()) + Vec2(0.0f, 55.0f);
                    const bool targetOk = (ttype == TargetType::SingleEnemy) ? hoveredMonsterUid_.isValid() : (hitTestAlly(pos) != nullptr);
                    arrow_->show(cardOrigin, pos, targetOk);
                }
            }
        } else if (pendingPotionSlot_ >= 0) {
            arrow_->show(hudBar_->potionSlotWorldPos(pendingPotionSlot_), pos, hoveredMonsterUid_.isValid());
        } else if (!draggingCard_) {
            auto* cardNode = handView_->hitTestCard(pos);
            const CardInstanceId nextHover = cardNode ? cardNode->cardUid() : CardInstanceId::invalid();
            if (nextHover != handView_->hoveredCard() && nextHover.isValid()) {
                AudioManager::instance().playSfx("card_hover");
            }
            handView_->setHoveredCard(nextHover);
        }
    };

    mouse->onMouseDown = [this](EventMouse* e) {
        if (hasBlockingOverlay()) return;
        if (e->getMouseButton() == EventMouse::MouseButton::BUTTON_RIGHT) {
            inspectedMonsterUid_ = MonsterInstanceId::invalid();
            inspectedHeroId_ = PlayerId::invalid();
            cancelSelection();
        }
    };

    mouse->onMouseScroll = [this](EventMouse* e) {
        if (hasBlockingOverlay() || draggingCard_) return;
        auto* engine = SceneNavigator::instance().run().combat();
        if (!engine || engine->isCombatOver()) return;
        const auto& hand = engine->handOf(SceneNavigator::instance().run().localPlayerId());
        if (hand.empty()) return;

        const float delta = e->getScrollY();
        if (std::abs(delta) < 0.001f) return;
        const int step = (delta > 0.0f) ? 1 : -1;
        const int n = static_cast<int>(hand.size());
        const CardInstanceId cur = handView_->hoveredCard();
        int idx = -1;
        for (int i = 0; i < n; ++i) {
            if (hand[static_cast<std::size_t>(i)].uid == cur) {
                idx = i;
                break;
            }
        }
        int nextIdx = 0;
        if (idx < 0) {
            nextIdx = (step > 0) ? 0 : (n - 1);
        } else {
            nextIdx = (idx + step + n) % n;
        }
        handView_->setHoveredCard(hand[static_cast<std::size_t>(nextIdx)].uid);
        AudioManager::instance().playSfx("card_hover");
        e->stopPropagation();
    };

    _eventDispatcher->addEventListenerWithSceneGraphPriority(mouse, this);
#endif

    if (run.isMultiplayer()) {
        SceneNavigator::instance().setOnCoopStateUpdated([this]() {
            syncCoopPartyStatusAndEndTurn();
        });
    }

    syncAllNodes();
    if (run.isMultiplayer()) {
        syncCoopPartyStatusAndEndTurn();
        ensureLocalCardChoiceOverlay();
    }
    showTurnBanner(std::string(actIdNameCn(run.currentActId())) + " · 第 " + std::to_string(run.currentFloor()) + " 层 - 第 1 回合", theme::kGoldText);
    AudioManager::instance().playSfx("turn_start");
    scheduleUpdate();
    return true;
}

void CombatScene::subscribeEvents() {
    auto& bus = SceneNavigator::instance().run().bus();

    subscriptions_.push_back(bus.subscribe<EnergyChangedEvent>([this](const EnergyChangedEvent& ev) {
        const PlayerId myId = SceneNavigator::instance().run().localPlayerId();
        if (ev.playerId != myId) return;
        updateEnergyOrbVisual(ev.current, ev.max);
        if (energyOrbRoot_ && lastEnergy_ >= 0 && ev.current != lastEnergy_) {
            energyOrbRoot_->stopActionByTag(9301);
            energyOrbRoot_->setScale(1.0f);
            ActionInterval* pulse = nullptr;
            if (ev.current > lastEnergy_) {
                pulse = Sequence::create(
                    ScaleTo::create(0.10f, 1.20f),
                    EaseBackOut::create(ScaleTo::create(0.16f, 1.0f)),
                    nullptr);
            } else {
                pulse = Sequence::create(
                    ScaleTo::create(0.06f, 0.88f),
                    EaseBackOut::create(ScaleTo::create(0.12f, 1.0f)),
                    nullptr);
            }
            pulse->setTag(9301);
            energyOrbRoot_->runAction(pulse);
        }
        lastEnergy_ = ev.current;
        auto* engine = SceneNavigator::instance().run().combat();
        if (engine) handView_->syncWithEngine(*engine, engine->findMonster(hoveredMonsterUid_), myId);
    }));

    subscriptions_.push_back(bus.subscribe<DeckShuffledEvent>([this](const DeckShuffledEvent& ev) {
        auto* engine = SceneNavigator::instance().run().combat();
        const PlayerId myId = SceneNavigator::instance().run().localPlayerId();
        if (!engine || ev.playerId != myId || !vfxLayer_) return;
        AudioManager::instance().playSfx("card_shuffle");
        const bool fast = SceneNavigator::instance().settings().fastMode;
        CardAnimEffects::playDeckShuffleEffect(
            vfxLayer_,
            Vec2(1216.0f, 72.0f),
            Vec2(64.0f, 72.0f),
            ev.cardCount,
            fast,
            [this]() {
                CardAnimEffects::playPilePulse(discardPileBtn_, vfxLayer_, Vec2(1216.0f, 72.0f),
                                               Color4F(0.95f, 0.72f, 0.28f, 0.75f));
            },
            [this]() {
                CardAnimEffects::playPilePulse(drawPileBtn_, vfxLayer_, Vec2(64.0f, 72.0f),
                                               Color4F(0.98f, 0.85f, 0.34f, 0.90f), "洗牌完毕");
            });
    }));

    subscriptions_.push_back(bus.subscribe<CardDrawnEvent>([this](const CardDrawnEvent& ev) {
        auto* engine = SceneNavigator::instance().run().combat();
        if (!engine || ev.playerId != SceneNavigator::instance().run().localPlayerId() || !handView_) return;
        if (ev.batchIndex == 0 || ev.batchTotal <= 2) {
            AudioManager::instance().playSfx("card_draw");
        }
        const bool fast = SceneNavigator::instance().settings().fastMode;
        const float extraDelay = ev.afterShuffle ? (fast ? 0.16f : 0.28f) : 0.0f;
        handView_->queueIncomingCardAnim(ev.cardUid, ev.sourceZone, ev.batchIndex, ev.batchTotal, extraDelay);
    }));

    subscriptions_.push_back(bus.subscribe<CardDiscardedEvent>([this](const CardDiscardedEvent& ev) {
        auto* engine = SceneNavigator::instance().run().combat();
        if (!engine || ev.playerId != SceneNavigator::instance().run().localPlayerId() || !handView_ || !vfxLayer_) return;
        const CardZone tz = ev.targetZone;
        handView_->animateAndDetachCardToPile(
            ev.cardUid, tz, ev.batchIndex, ev.batchTotal, vfxLayer_,
            [this, tz]() {
                if (tz == CardZone::DiscardPile) {
                    CardAnimEffects::playPilePulse(discardPileBtn_, vfxLayer_, Vec2(1216.0f, 72.0f),
                                                   Color4F(0.92f, 0.66f, 0.28f, 0.85f));
                } else if (tz == CardZone::ExhaustPile) {
                    CardAnimEffects::playPilePulse(exhaustPileBtn_, vfxLayer_, Vec2(1216.0f, 142.0f),
                                                   Color4F(0.96f, 0.36f, 0.24f, 0.88f));
                } else if (tz == CardZone::DrawPile) {
                    CardAnimEffects::playPilePulse(drawPileBtn_, vfxLayer_, Vec2(64.0f, 72.0f),
                                                   Color4F(0.45f, 0.85f, 1.0f, 0.85f));
                }
            });
    }));

    subscriptions_.push_back(bus.subscribe<CardAddedToPileEvent>([this](const CardAddedToPileEvent& ev) {
        auto* engine = SceneNavigator::instance().run().combat();
        if (!engine || ev.playerId != SceneNavigator::instance().run().localPlayerId() || !vfxLayer_) return;
        const bool fast = SceneNavigator::instance().settings().fastMode;
        CardInstance snap;
        snap.uid = ev.cardUid;
        snap.defId = ev.cardId;
        snap.upgraded = ev.upgraded;

        Vec2 fromPos(430.0f, 340.0f);
        if (ev.sourceZone == CardZone::DiscardPile) fromPos = Vec2(1216.0f, 72.0f);
        else if (ev.sourceZone == CardZone::DrawPile) fromPos = Vec2(64.0f, 72.0f);

        Vec2 toPos(1216.0f, 72.0f);
        ui::Button* dstBtn = discardPileBtn_;
        Color4F ringCol(0.92f, 0.66f, 0.28f, 0.85f);
        if (ev.targetZone == CardZone::DrawPile) {
            toPos = Vec2(64.0f, 72.0f);
            dstBtn = drawPileBtn_;
            ringCol = Color4F(0.45f, 0.85f, 1.0f, 0.85f);
        } else if (ev.targetZone == CardZone::ExhaustPile) {
            toPos = Vec2(1216.0f, 142.0f);
            dstBtn = exhaustPileBtn_;
            ringCol = Color4F(0.96f, 0.36f, 0.24f, 0.88f);
        }

        CardAnimEffects::playCardFlyBetweenZones(
            vfxLayer_, snap, fromPos, toPos, ev.sourceZone == CardZone::Generated, fast,
            [this, dstBtn, toPos, ringCol]() {
                CardAnimEffects::playPilePulse(dstBtn, vfxLayer_, toPos, ringCol);
            });
    }));

    subscriptions_.push_back(bus.subscribe<CardUpgradedInCombatEvent>([this](const CardUpgradedInCombatEvent& ev) {
        auto* engine = SceneNavigator::instance().run().combat();
        if (!engine || ev.playerId != SceneNavigator::instance().run().localPlayerId()) return;
        if (ev.batchIndex == 0) AudioManager::instance().playSfx("card_upgrade");
        const bool fast = SceneNavigator::instance().settings().fastMode;
        if (ev.zone == CardZone::Hand && handView_) {
            if (auto* cn = handView_->findCardNode(ev.cardUid)) {
                cn->playUpgradeEffect(static_cast<float>(ev.batchIndex) * (fast ? 0.035f : 0.06f));
            }
        } else if (ev.batchIndex == 0 && vfxLayer_) {
            if (ev.zone == CardZone::DrawPile) {
                CardAnimEffects::playPilePulse(drawPileBtn_, vfxLayer_, Vec2(64.0f, 72.0f),
                                               Color4F(1.0f, 0.88f, 0.32f, 0.92f), "+升级");
            } else if (ev.zone == CardZone::DiscardPile) {
                CardAnimEffects::playPilePulse(discardPileBtn_, vfxLayer_, Vec2(1216.0f, 72.0f),
                                               Color4F(1.0f, 0.88f, 0.32f, 0.92f), "+升级");
            }
        }
    }));

    subscriptions_.push_back(bus.subscribe<HandChangedEvent>([this](const HandChangedEvent& ev) {
        auto* engine = SceneNavigator::instance().run().combat();
        const PlayerId myId = SceneNavigator::instance().run().localPlayerId();
        if (engine && ev.playerId == myId) handView_->syncWithEngine(*engine, engine->findMonster(hoveredMonsterUid_), myId);
    }));

    subscriptions_.push_back(bus.subscribe<PilesChangedEvent>([this](const PilesChangedEvent& ev) {
        if (ev.playerId != SceneNavigator::instance().run().localPlayerId()) return;
        drawCountLabel_->setString(std::to_string(ev.drawCount));
        discardCountLabel_->setString(std::to_string(ev.discardCount));
        exhaustCountLabel_->setString(std::to_string(ev.exhaustCount));
    }));

    subscriptions_.push_back(bus.subscribe<TurnChangedEvent>([this](const TurnChangedEvent& ev) {
        if (ev.isPlayerTurn) {
            showTurnBanner("玩家回合 (" + std::to_string(ev.turnNumber) + ")", theme::kBlueText);
            if (ev.turnNumber > 1) AudioManager::instance().playSfx("turn_start");
            endTurnBtn_->setEnabled(true);
            endTurnBtn_->setOpacity(255);
        } else {
            showTurnBanner("敌人回合", theme::kRedText);
            AudioManager::instance().playSfx("turn_end");
            endTurnBtn_->setEnabled(false);
            endTurnBtn_->setOpacity(130);
        }
        syncAllNodes();
    }));

    subscriptions_.push_back(bus.subscribe<CardPlayStartedEvent>([this](const CardPlayStartedEvent& ev) {
        auto& runRef = SceneNavigator::instance().run();
        auto* engine = runRef.combat();
        const PlayerId myId = runRef.localPlayerId();
        Player* actor = engine ? engine->findPlayer(ev.playerId) : nullptr;
        const CharacterClass cls = actor ? actor->characterClass : CharacterClass::Ironclad;

        AudioManager::instance().playSfx("card_play");
        if (ev.exhausted) {
            AudioManager::instance().playSfx("card_exhaust");
        }
        if (const auto* cdef = ContentDatabase::instance().findCard(ev.cardId)) {
            if (cdef->sly) AudioManager::instance().playSfx("card_sly");
            if (cdef->shoot) AudioManager::instance().playSfx("fool_shoot");
            else if (cdef->dislodge) AudioManager::instance().playSfx("fool_dislodge");
        }
        if (ev.cardType == CardType::Attack) {
            if (cls == CharacterClass::Defect) AudioManager::instance().playSfx("atk_magic");
            else if (ev.isAoe) AudioManager::instance().playSfx("atk_heavy");
            else AudioManager::instance().playSfx("atk_slash");
        }

        if (ev.playerId == myId && vfxLayer_ && handView_) {
            Vec2 destPos(640.0f, 410.0f);
            if (ev.targetMonster.isValid()) {
                if (auto* mn = findMonsterNode(ev.targetMonster)) {
                    destPos = mn->getPosition() + Vec2(0.0f, 105.0f);
                }
            }
            const bool isExhaust = ev.exhausted;
            const bool isPower = (ev.cardType == CardType::Power);
            handView_->animateAndDetachPlayedCard(
                ev.cardUid, destPos, isExhaust, isPower, vfxLayer_,
                [this, isExhaust]() {
                    if (!vfxLayer_) return;
                    if (isExhaust) {
                        CardAnimEffects::playPilePulse(exhaustPileBtn_, vfxLayer_, Vec2(1216.0f, 142.0f),
                                                       Color4F(0.96f, 0.36f, 0.24f, 0.88f));
                    } else {
                        CardAnimEffects::playPilePulse(discardPileBtn_, vfxLayer_, Vec2(1216.0f, 72.0f),
                                                       Color4F(0.92f, 0.66f, 0.28f, 0.85f));
                    }
                });
        }

        if (auto* hNode = findHeroNode(ev.playerId)) {
            if (ev.cardType == CardType::Attack) {
                hNode->playAttackAction(true, ev.isAoe, 1);
                if (ev.isAoe && vfxLayer_) {
                    SpriteAnimLibrary::instance().spawnVfxOnce(
                        heroSlashVfxKey(cls), vfxLayer_, Vec2(885.0f, 355.0f), 22, 1.35f, false);
                }
            } else {
                hNode->playCastAction(ev.cardType == CardType::Power, false);
            }
            if (ev.playerId != myId) {
                const auto* cdef = ContentDatabase::instance().findCard(ev.cardId);
                if (cdef) {
                    hNode->spawnFloatingText("打出：" + cdef->name, theme::kGoldText, 16.0f, 44.0f);
                }
            }
        }
    }));

    subscriptions_.push_back(bus.subscribe<CardPlayedEvent>([this](const CardPlayedEvent& ev) {
        auto* engine = SceneNavigator::instance().run().combat();
        if (ostyRoot_ && ostyRoot_->isVisible() && engine &&
            ev.playerId == SceneNavigator::instance().run().localPlayerId() &&
            engine->findPlayer(ev.playerId) && engine->findPlayer(ev.playerId)->ostyHp > 0 && ostySprite_) {
            ostySprite_->stopActionByTag(9150);
            auto* pulse = Sequence::create(
                MoveTo::create(0.07f, Vec2(28.0f, 24.0f)),
                EaseBackOut::create(MoveTo::create(0.14f, Vec2(0.0f, 16.0f))),
                nullptr);
            pulse->setTag(9150);
            ostySprite_->runAction(pulse);
        }
        syncAllNodes();
    }));

    subscriptions_.push_back(bus.subscribe<PlayerTurnReadyEvent>([this](const PlayerTurnReadyEvent& ev) {
        if (ev.playerId != SceneNavigator::instance().run().localPlayerId()) {
            if (auto* hNode = findHeroNode(ev.playerId)) {
                hNode->spawnFloatingText(ev.ready ? "[已结束]" : "取消结束",
                                         ev.ready ? theme::kGreenText : theme::kGoldText, 16.0f, 32.0f);
            }
        }
        syncAllNodes();
    }));

    subscriptions_.push_back(bus.subscribe<PlayerDownedEvent>([this](const PlayerDownedEvent& ev) {
        if (auto* hNode = findHeroNode(ev.playerId)) {
            hNode->spawnFloatingText("已倒地", theme::kRedText, 22.0f, 26.0f);
        }
        syncAllNodes();
    }));

    subscriptions_.push_back(bus.subscribe<PlayerRevivedEvent>([this](const PlayerRevivedEvent& ev) {
        if (auto* hNode = findHeroNode(ev.playerId)) {
            hNode->spawnFloatingText("复活 +" + std::to_string(ev.revivedHp), theme::kGreenText, 22.0f, 26.0f);
        }
        syncAllNodes();
    }));

    subscriptions_.push_back(bus.subscribe<MonsterAttackAnimEvent>([this](const MonsterAttackAnimEvent& ev) {
        if (auto* mn = findMonsterNode(ev.monsterUid)) {
            if (ev.hitCount > 0) {
                const bool heavy = (ev.hitCount >= 2) || (ev.intentType == IntentType::AttackDebuff) ||
                                   (ev.intentType == IntentType::AttackBuff);
                mn->playAttackAction(false, heavy, ev.hitCount);
            } else {
                const bool isDebuff = (ev.intentType == IntentType::Debuff) || (ev.intentType == IntentType::StrongDebuff);
                const bool isBuff = (ev.intentType == IntentType::Buff) || (ev.intentType == IntentType::DefendBuff);
                mn->playCastAction(isBuff, isDebuff);
            }
        }
    }));

    subscriptions_.push_back(bus.subscribe<DamageDealtEvent>([this](const DamageDealtEvent& ev) {
        const bool blockBroken = (ev.blocked > 0 && ev.amount > 0);
        auto* engine = SceneNavigator::instance().run().combat();
        Player* actor = engine ? engine->findPlayer(ev.playerId) : nullptr;
        const std::string heroVfx = actor ? heroSlashVfxKey(actor->characterClass) : std::string("vfx_slash_fire");
        if (blockBroken) {
            AudioManager::instance().playSfx("block_break");
        }
        if (ev.targetIsPlayer) {
            if (ev.amount > 0) AudioManager::instance().playSfx("hit_player");
            if (auto* hNode = findHeroNode(ev.playerId)) {
                hNode->playHitEffect(ev.amount, ev.blocked, blockBroken, "vfx_monster_claw");
            }
            if (ev.amount >= 8) shakeScreen(7.0f);
        } else if (auto* mn = findMonsterNode(ev.targetMonster)) {
            if (ev.amount > 0) AudioManager::instance().playSfx("hit_enemy");
            mn->playHitEffect(ev.amount, ev.blocked, blockBroken, heroVfx);
            if (ev.amount >= 10) shakeScreen(5.0f);
        }
        syncAllNodes();
    }));

    subscriptions_.push_back(bus.subscribe<BlockGainedEvent>([this](const BlockGainedEvent& ev) {
        if (ev.amount > 0) AudioManager::instance().playSfx("block_gain");
        if (ev.targetIsPlayer) {
            if (auto* hNode = findHeroNode(ev.playerId)) hNode->playBlockGainEffect(ev.amount);
        } else if (auto* mn = findMonsterNode(ev.targetMonster)) {
            mn->playBlockGainEffect(ev.amount);
        }
        syncAllNodes();
    }));

    subscriptions_.push_back(bus.subscribe<BlockClearedEvent>([this](const BlockClearedEvent& ev) {
        if (ev.targetIsPlayer) {
            if (auto* hNode = findHeroNode(ev.playerId)) hNode->playBlockBreakEffect(false);
        } else if (auto* mn = findMonsterNode(ev.targetMonster)) {
            mn->playBlockBreakEffect(false);
        }
        syncAllNodes();
    }));

    subscriptions_.push_back(bus.subscribe<HealedEvent>([this](const HealedEvent& ev) {
        if (ev.amount > 0) AudioManager::instance().playSfx("heal");
        if (ev.targetIsPlayer) {
            if (auto* hNode = findHeroNode(ev.playerId)) {
                hNode->spawnFloatingText("+" + std::to_string(ev.amount) + " 生命", theme::kGreenText);
            }
        }
        syncAllNodes();
    }));

    subscriptions_.push_back(bus.subscribe<PowerChangedEvent>([this](const PowerChangedEvent& ev) {
        if (ev.delta > 0 ||
            ((ev.power == PowerId::Strength || ev.power == PowerId::Dexterity) && ev.delta < 0)) {
            if (ev.power != PowerId::LoseStrengthEot && ev.power != PowerId::GainStrengthEot) {
                const bool debuff = isDebuffPower(ev.power) || ev.delta < 0;
                if (ev.power == PowerId::Doom) AudioManager::instance().playSfx("necro_doom");
                else if (ev.power == PowerId::Poison) AudioManager::instance().playSfx("silent_poison");
                else AudioManager::instance().playSfx(debuff ? "debuff_apply" : "buff_apply");
                const std::string lbl = (ev.delta > 0 ? "+" : "") + std::to_string(ev.delta) + " " + powerNameCn(ev.power);
                if (ev.targetIsPlayer) {
                    if (auto* hNode = findHeroNode(ev.playerId)) hNode->playPowerPulse(debuff, lbl);
                } else if (auto* mn = findMonsterNode(ev.targetMonster)) {
                    mn->playPowerPulse(debuff, lbl);
                }
            }
        }
        syncAllNodes();
    }));

    subscriptions_.push_back(bus.subscribe<StarChangedEvent>([this](const StarChangedEvent& ev) {
        const PlayerId myId = SceneNavigator::instance().run().localPlayerId();
        if (ev.playerId != myId) return;
        AudioManager::instance().playSfx("regent_star");
        updateHeroCompanionVisuals();
        auto* engine = SceneNavigator::instance().run().combat();
        if (engine) handView_->syncWithEngine(*engine, engine->findMonster(hoveredMonsterUid_), myId);
    }));

    subscriptions_.push_back(bus.subscribe<OstyChangedEvent>([this](const OstyChangedEvent& ev) {
        const PlayerId myId = SceneNavigator::instance().run().localPlayerId();
        if (ev.playerId != myId) return;
        AudioManager::instance().playSfx("necro_osty");
        updateHeroCompanionVisuals();
        auto* engine = SceneNavigator::instance().run().combat();
        if (engine) handView_->syncWithEngine(*engine, engine->findMonster(hoveredMonsterUid_), myId);
    }));

    subscriptions_.push_back(bus.subscribe<OrbChangedEvent>([this](const OrbChangedEvent& ev) {
        AudioManager::instance().playSfx(ev.isEvoke ? "defect_evoke" : "defect_channel");
        AudioManager::instance().playSfx(orbSfxForType(ev.orbType));
        if (auto* hNode = findHeroNode(ev.playerId)) {
            hNode->playOrbPulse(ev.orbType, ev.isEvoke);
        }
        syncAllNodes();
    }));

    subscriptions_.push_back(bus.subscribe<ArrowChangedEvent>([this](const ArrowChangedEvent& ev) {
        if (ev.isDislodge) {
            AudioManager::instance().playSfx("fool_dislodge");
        } else if (ev.impaledOnTarget > 0) {
            AudioManager::instance().playSfx("fool_impale");
        } else {
            AudioManager::instance().playSfx("fool_shoot");
        }
        if (ev.targetMonster.isValid()) {
            if (auto* mn = findMonsterNode(ev.targetMonster)) {
                mn->playArrowPulse(ev.isDislodge);
            }
        }
        syncAllNodes();
    }));

    subscriptions_.push_back(bus.subscribe<ElementalReactionEvent>([this](const ElementalReactionEvent& ev) {
        AudioManager::instance().playSfx("atk_magic");
        if (ev.targetMonster.isValid()) {
            if (auto* mn = findMonsterNode(ev.targetMonster)) {
                mn->playReactionEffect(ev.reaction);
            }
        }
        syncAllNodes();
    }));

    subscriptions_.push_back(bus.subscribe<DendroCoresChangedEvent>([this](const DendroCoresChangedEvent&) {
        syncAllNodes();
    }));

    subscriptions_.push_back(bus.subscribe<SfxTriggerEvent>([](const SfxTriggerEvent& ev) {
        if (!ev.sfxId.empty()) {
            AudioManager::instance().playSfx(ev.sfxId);
        }
    }));

    subscriptions_.push_back(bus.subscribe<AchievementUnlockedEvent>([this](const AchievementUnlockedEvent& ev) {
        AchievementsOverlay::showUnlockToast(this, ev.title, ev.desc);
    }));

    subscriptions_.push_back(bus.subscribe<MonsterIntentChangedEvent>([this](const MonsterIntentChangedEvent&) {
        syncAllNodes();
    }));

    subscriptions_.push_back(bus.subscribe<MonsterSpawnedEvent>([this](const MonsterSpawnedEvent&) {
        rebuildMonsters();
        syncAllNodes();
    }));

    subscriptions_.push_back(bus.subscribe<MonsterDiedEvent>([this](const MonsterDiedEvent& ev) {
        AudioManager::instance().playSfx("death_enemy");
        if (auto* mn = findMonsterNode(ev.monsterUid)) {
            mn->playDeathEffect();
        }
        syncAllNodes();
    }));

    subscriptions_.push_back(bus.subscribe<PotionUsedEvent>([this](const PotionUsedEvent& ev) {
        AudioManager::instance().playSfx("potion_use");
        if (ev.playerId != SceneNavigator::instance().run().localPlayerId()) {
            if (auto* hNode = findHeroNode(ev.playerId)) {
                const auto* pdef = ContentDatabase::instance().findPotion(ev.potionId);
                if (pdef) {
                    hNode->spawnFloatingText("使用：" + pdef->name, theme::kBlueText, 16.0f, 36.0f);
                }
            }
        }
        hudBar_->refresh();
        syncAllNodes();
    }));

    subscriptions_.push_back(bus.subscribe<CardChoiceRequestedEvent>([this](const CardChoiceRequestedEvent& ev) {
        auto& runRef = SceneNavigator::instance().run();
        const PlayerId myId = runRef.localPlayerId();
        if (ev.playerId != myId) return;
        auto* engine = runRef.combat();
        if (!engine || !engine->hasPendingCardChoice(myId)) return;
        cancelSelection();
        if (auto* prev = getChildByName("modal_overlay")) {
            prev->removeFromParent();
        }
        auto* ov = DeckViewerOverlay::createCombatChoice(
            ev.promptTitle,
            engine->pendingCardChoiceOf(myId).candidates,
            ev.requiredCount,
            [this](std::vector<CardInstanceId> picked) {
                auto& r = SceneNavigator::instance().run();
                if (r.isMultiplayer()) {
                    GameCommand cmd;
                    cmd.type = CommandType::ResolveCardChoice;
                    cmd.chosenCardUids = std::move(picked);
                    SceneNavigator::instance().submitGameCommand(cmd);
                } else if (auto* eng = r.combat()) {
                    eng->resolvePendingCardChoice(picked);
                }
                syncAllNodes();
            });
        ov->setName("modal_overlay");
        addChild(ov, 45);
    }));

    subscriptions_.push_back(bus.subscribe<CardChoiceResolvedEvent>([this](const CardChoiceResolvedEvent&) {
        syncAllNodes();
    }));
}

void CombatScene::rebuildMonsters() {
    for (auto* mn : monsterNodes_) {
        mn->removeFromParent();
    }
    monsterNodes_.clear();

    auto* engine = SceneNavigator::instance().run().combat();
    if (!engine) return;

    std::vector<const Monster*> living;
    for (const auto& m : engine->monsters()) {
        if (m.isAlive()) living.push_back(&m);
    }
    const int n = static_cast<int>(living.size());
    const float baseCenterX = (n == 1) ? 920.0f : 890.0f;
    const float spacing = (n >= 3) ? 195.0f : 235.0f;
    const float startX = baseCenterX - (n - 1) * 0.5f * spacing;

    for (int i = 0; i < n; ++i) {
        auto* mn = CombatantNode::createMonster(*living[static_cast<std::size_t>(i)]);
        mn->setPosition(Vec2(startX + i * spacing, 260.0f));
        arenaLayer_->addChild(mn, 5);
        monsterNodes_.push_back(mn);
    }
    refreshMonsterTargetHighlights();
}

void CombatScene::syncCoopPartyStatusAndEndTurn() {
    auto& runRef = SceneNavigator::instance().run();
    auto* engine = runRef.combat();
    if (!runRef.isMultiplayer()) return;

    const PlayerId myId = runRef.localPlayerId();
    const Player* myPtr = engine ? engine->findPlayer(myId) : &runRef.localPlayer();

    for (const auto& pr : heroReadyLabels_) {
        const Player* pl = engine ? engine->findPlayer(pr.first) : runRef.findPlayerById(pr.first);
        if (!pl || !pl->isAlive()) {
            pr.second->setString(pl ? "[已倒地]" : "");
            pr.second->setColor(theme::kRedText);
        } else if (engine && engine->hasPendingCardChoice(pr.first)) {
            pr.second->setString("[选牌中]");
            pr.second->setColor(theme::kGoldText);
        } else if (engine && engine->isPlayerTurnForcedEnded(pr.first)) {
            pr.second->setString("[强制结束]");
            pr.second->setColor(theme::kRedText);
        } else if (engine && engine->isPlayerTurnReady(pr.first)) {
            pr.second->setString("[已结束]");
            pr.second->setColor(theme::kGreenText);
        } else {
            pr.second->setString("");
        }
    }

    if (partyStatusBar_) {
        partyStatusBar_->removeAllChildren();
        const auto party = engine ? engine->party() : runRef.partyPlayers();
        const int count = static_cast<int>(party.size());
        if (count > 0) {
            const float chipW = 248.0f;
            const float gap = 12.0f;
            const float totalW = count * chipW + (count - 1) * gap;
            float cx = -totalW * 0.5f + chipW * 0.5f;
            for (const Player* pl : party) {
                if (!pl) continue;
                const bool isMe = (pl->uid == myId);
                std::string tag = "[操作中]";
                Color4F borderCol(0.45f, 0.58f, 0.80f, 0.85f);
                Color4F fillCol(0.06f, 0.08f, 0.14f, 0.88f);
                Color3B tagCol = theme::kBlueText;

                if (!pl->isAlive()) {
                    tag = "[已倒地]";
                    borderCol = Color4F(0.88f, 0.28f, 0.28f, 0.92f);
                    fillCol = Color4F(0.16f, 0.05f, 0.06f, 0.90f);
                    tagCol = theme::kRedText;
                } else if (engine && engine->hasPendingCardChoice(pl->uid)) {
                    tag = "[选牌中]";
                    borderCol = Color4F(0.95f, 0.78f, 0.30f, 0.95f);
                    fillCol = Color4F(0.16f, 0.13f, 0.05f, 0.90f);
                    tagCol = theme::kGoldText;
                } else if (engine && engine->isPlayerTurnForcedEnded(pl->uid)) {
                    tag = "[强制结束]";
                    borderCol = Color4F(0.90f, 0.35f, 0.30f, 0.92f);
                    tagCol = theme::kRedText;
                } else if (engine && engine->isPlayerTurnReady(pl->uid)) {
                    tag = "[已结束]";
                    borderCol = Color4F(0.28f, 0.86f, 0.45f, 0.95f);
                    fillCol = Color4F(0.05f, 0.16f, 0.09f, 0.90f);
                    tagCol = theme::kGreenText;
                }

                auto* chip = DrawNode::create();
                chip->drawSolidRect(Vec2(cx - chipW * 0.5f, -14.0f), Vec2(cx + chipW * 0.5f, 14.0f), fillCol);
                chip->drawRect(Vec2(cx - chipW * 0.5f, -14.0f), Vec2(cx + chipW * 0.5f, 14.0f), borderCol);
                partyStatusBar_->addChild(chip, 0);

                std::string nameStr = pl->name() + (isMe ? "(我)" : "");
                if (pl->block() > 0) {
                    nameStr += " " + std::to_string(pl->hp()) + "/" + std::to_string(pl->maxHp()) + " 盾" + std::to_string(pl->block());
                } else {
                    nameStr += " " + std::to_string(pl->hp()) + "/" + std::to_string(pl->maxHp());
                }
                auto* nl = UiTheme::makeLabel(nameStr, 12.0f, isMe ? theme::kGoldText : theme::kCreamText);
                nl->setAnchorPoint(Vec2(0.0f, 0.5f));
                nl->setDimensions(170.0f, 22.0f);
                nl->setVerticalAlignment(TextVAlignment::CENTER);
                nl->setOverflow(Label::Overflow::SHRINK);
                nl->setPosition(Vec2(cx - chipW * 0.5f + 8.0f, 0.0f));
                partyStatusBar_->addChild(nl, 1);

                auto* tl = UiTheme::makeLabel(tag, 12.0f, tagCol);
                tl->setAnchorPoint(Vec2(1.0f, 0.5f));
                tl->setPosition(Vec2(cx + chipW * 0.5f - 7.0f, 0.0f));
                partyStatusBar_->addChild(tl, 1);

                cx += chipW + gap;
            }
        }
    }

    if (endTurnBtn_ && engine && myPtr) {
        const bool meReady = engine->isPlayerTurnReady(myId);
        const bool forcedEnd = engine->isPlayerTurnForcedEnded(myId);
        const bool canToggleEnd = myPtr->isAlive() && !engine->isCombatOver() &&
                                  !engine->hasPendingCardChoice(myId) && !forcedEnd &&
                                  (engine->phase() == CombatPhase::PlayerInput ||
                                   engine->phase() == CombatPhase::WaitingForCardChoice);
        endTurnBtn_->setEnabled(canToggleEnd);
        endTurnBtn_->setOpacity(canToggleEnd ? 255 : 130);
        if (auto* lbl = dynamic_cast<Label*>(endTurnBtn_->getChildByName("btn_label"))) {
            const std::string prog = std::to_string(engine->livingReadyCount()) + "/" + std::to_string(engine->livingPlayerCount());
            lbl->setString(meReady ? ("取消结束 (" + prog + ")") : ("结束回合 (" + prog + ")"));
            lbl->setColor(meReady ? theme::kGoldText : theme::kCreamText);
        }
        if (turnHintLabel_) {
            if (forcedEnd) {
                turnHintLabel_->setString("时间扭曲已触发：本回合强制结束！");
                turnHintLabel_->setColor(theme::kRedText);
            } else if (engine->isRestrictedByVelvetChoker(myId)) {
                turnHintLabel_->setString("天鹅绒颈圈：本回合已达 6/6 张出牌上限！");
                turnHintLabel_->setColor(theme::kRedText);
            } else if (engine->isRestrictedByRinging(myId)) {
                turnHintLabel_->setString("耳鸣状态：本回合已达 1/1 张出牌上限！");
                turnHintLabel_->setColor(theme::kRedText);
            } else if (engine->hasAnyPendingCardChoice() && !engine->hasPendingCardChoice(myId)) {
                const Player* waiter = engine->findPlayer(engine->pendingCardChoicePlayer());
                const std::string wName = waiter ? waiter->name() : "队友";
                turnHintLabel_->setString("等待队友 [" + wName + "] 选择卡牌...");
                turnHintLabel_->setColor(theme::kGoldText);
            } else if (meReady && !forcedEnd) {
                turnHintLabel_->setString("你已结束回合（再次点击「取消结束」可继续出牌与用药水）");
                turnHintLabel_->setColor(theme::kGreenText);
            } else if (!activeCardUid_.isValid() && pendingPotionSlot_ < 0) {
                turnHintLabel_->setString("");
            }
        }
    }
}

void CombatScene::ensureLocalCardChoiceOverlay() {
    auto& runRef = SceneNavigator::instance().run();
    auto* engine = runRef.combat();
    if (!engine || !runRef.isMultiplayer()) return;
    const PlayerId myId = runRef.localPlayerId();
    auto* existing = getChildByName("modal_overlay");
    if (engine->hasPendingCardChoice(myId)) {
        if (existing) return;
        cancelSelection();
        const auto& req = engine->pendingCardChoiceOf(myId);
        auto* ov = DeckViewerOverlay::createCombatChoice(
            req.promptTitle,
            req.candidates,
            req.requiredCount,
            [](std::vector<CardInstanceId> picked) {
                GameCommand cmd;
                cmd.type = CommandType::ResolveCardChoice;
                cmd.chosenCardUids = std::move(picked);
                SceneNavigator::instance().submitGameCommand(cmd);
            });
        ov->setName("modal_overlay");
        addChild(ov, 45);
    }
}

void CombatScene::playCoopVisualEvent(const NetVisualEvent& ev) {
    auto& runRef = SceneNavigator::instance().run();
    auto* engine = runRef.combat();
    const PlayerId myId = runRef.localPlayerId();
    const bool fast = SceneNavigator::instance().settings().fastMode;

    switch (ev.kind) {
        case NetVisualEventKind::TurnChanged:
            if (ev.boolA) {
                showTurnBanner("玩家回合 (" + std::to_string(ev.intA) + ")", theme::kBlueText);
                AudioManager::instance().playSfx("turn_start");
            } else {
                showTurnBanner("敌人回合", theme::kRedText);
                AudioManager::instance().playSfx("turn_end");
            }
            syncCoopPartyStatusAndEndTurn();
            break;
        case NetVisualEventKind::CardPlayStarted: {
            AudioManager::instance().playSfx("card_play");
            if (ev.boolA) AudioManager::instance().playSfx("card_exhaust");
            Player* actor = engine ? engine->findPlayer(ev.playerId) : nullptr;
            const CharacterClass cls = actor ? actor->characterClass : CharacterClass::Ironclad;
            if (ev.playerId == myId && vfxLayer_ && handView_) {
                Vec2 destPos(640.0f, 410.0f);
                if (ev.targetMonster.isValid()) {
                    if (auto* mn = findMonsterNode(ev.targetMonster)) {
                        destPos = mn->getPosition() + Vec2(0.0f, 105.0f);
                    }
                }
                const bool isExhaust = ev.boolA;
                const bool isPower = (static_cast<CardType>(ev.intA) == CardType::Power);
                handView_->animateAndDetachPlayedCard(
                    ev.cardUid, destPos, isExhaust, isPower, vfxLayer_,
                    [this, isExhaust]() {
                        if (!vfxLayer_) return;
                        if (isExhaust) {
                            CardAnimEffects::playPilePulse(exhaustPileBtn_, vfxLayer_, Vec2(1216.0f, 142.0f),
                                                           Color4F(0.96f, 0.36f, 0.24f, 0.88f));
                        } else {
                            CardAnimEffects::playPilePulse(discardPileBtn_, vfxLayer_, Vec2(1216.0f, 72.0f),
                                                           Color4F(0.92f, 0.66f, 0.28f, 0.85f));
                        }
                    });
            }
            if (auto* hNode = findHeroNode(ev.playerId)) {
                const auto ctype = static_cast<CardType>(ev.intA);
                if (ctype == CardType::Attack) {
                    hNode->playAttackAction(true, ev.boolB, 1);
                    if (ev.boolB && vfxLayer_) {
                        SpriteAnimLibrary::instance().spawnVfxOnce(
                            heroSlashVfxKey(cls), vfxLayer_, Vec2(885.0f, 355.0f), 22, 1.35f, false);
                    }
                } else {
                    hNode->playCastAction(ctype == CardType::Power, false);
                }
                if (ev.playerId != myId) {
                    if (const auto* cdef = ContentDatabase::instance().findCard(ev.strA)) {
                        hNode->spawnFloatingText("打出：" + cdef->name, theme::kGoldText, 16.0f, 44.0f);
                    }
                }
            }
            break;
        }
        case NetVisualEventKind::CardPlayed:
            if (ostyRoot_ && ostyRoot_->isVisible() && engine &&
                ev.playerId == myId && engine->findPlayer(ev.playerId) &&
                engine->findPlayer(ev.playerId)->ostyHp > 0 && ostySprite_) {
                ostySprite_->stopActionByTag(9150);
                auto* pulse = Sequence::create(
                    MoveTo::create(0.07f, Vec2(28.0f, 24.0f)),
                    EaseBackOut::create(MoveTo::create(0.14f, Vec2(0.0f, 16.0f))),
                    nullptr);
                pulse->setTag(9150);
                ostySprite_->runAction(pulse);
            }
            break;
        case NetVisualEventKind::CardDrawn:
            if (ev.playerId == myId && handView_) {
                if (ev.intB == 0 || ev.intC <= 2) AudioManager::instance().playSfx("card_draw");
                const float extraDelay = ev.boolB ? (fast ? 0.16f : 0.28f) : 0.0f;
                handView_->queueIncomingCardAnim(ev.cardUid, static_cast<CardZone>(ev.intA), ev.intB, ev.intC, extraDelay);
            }
            break;
        case NetVisualEventKind::CardDiscarded:
            if (ev.playerId == myId && handView_ && vfxLayer_) {
                const CardZone tz = static_cast<CardZone>(ev.intA);
                handView_->animateAndDetachCardToPile(
                    ev.cardUid, tz, ev.intB, ev.intC, vfxLayer_,
                    [this, tz]() {
                        if (tz == CardZone::DiscardPile) {
                            CardAnimEffects::playPilePulse(discardPileBtn_, vfxLayer_, Vec2(1216.0f, 72.0f),
                                                           Color4F(0.92f, 0.66f, 0.28f, 0.85f));
                        } else if (tz == CardZone::ExhaustPile) {
                            CardAnimEffects::playPilePulse(exhaustPileBtn_, vfxLayer_, Vec2(1216.0f, 142.0f),
                                                           Color4F(0.96f, 0.36f, 0.24f, 0.88f));
                        } else if (tz == CardZone::DrawPile) {
                            CardAnimEffects::playPilePulse(drawPileBtn_, vfxLayer_, Vec2(64.0f, 72.0f),
                                                           Color4F(0.45f, 0.85f, 1.0f, 0.85f));
                        }
                    });
            }
            break;
        case NetVisualEventKind::CardAddedToPile:
            if (ev.playerId == myId && vfxLayer_) {
                CardInstance snap;
                snap.uid = ev.cardUid;
                snap.defId = ev.strA;
                snap.upgraded = ev.boolA;
                const auto src = static_cast<CardZone>(ev.intA);
                const auto dst = static_cast<CardZone>(ev.intB);
                Vec2 fromPos(430.0f, 340.0f);
                if (src == CardZone::DiscardPile) fromPos = Vec2(1216.0f, 72.0f);
                else if (src == CardZone::DrawPile) fromPos = Vec2(64.0f, 72.0f);
                Vec2 toPos(1216.0f, 72.0f);
                ui::Button* dstBtn = discardPileBtn_;
                Color4F ringCol(0.92f, 0.66f, 0.28f, 0.85f);
                if (dst == CardZone::DrawPile) {
                    toPos = Vec2(64.0f, 72.0f);
                    dstBtn = drawPileBtn_;
                    ringCol = Color4F(0.45f, 0.85f, 1.0f, 0.85f);
                } else if (dst == CardZone::ExhaustPile) {
                    toPos = Vec2(1216.0f, 142.0f);
                    dstBtn = exhaustPileBtn_;
                    ringCol = Color4F(0.96f, 0.36f, 0.24f, 0.88f);
                }
                CardAnimEffects::playCardFlyBetweenZones(
                    vfxLayer_, snap, fromPos, toPos, src == CardZone::Generated, fast,
                    [this, dstBtn, toPos, ringCol]() {
                        CardAnimEffects::playPilePulse(dstBtn, vfxLayer_, toPos, ringCol);
                    });
            }
            break;
        case NetVisualEventKind::DeckShuffled:
            if (ev.playerId == myId && vfxLayer_) {
                AudioManager::instance().playSfx("card_shuffle");
                CardAnimEffects::playDeckShuffleEffect(
                    vfxLayer_, Vec2(1216.0f, 72.0f), Vec2(64.0f, 72.0f), ev.intA, fast,
                    [this]() {
                        CardAnimEffects::playPilePulse(discardPileBtn_, vfxLayer_, Vec2(1216.0f, 72.0f),
                                                       Color4F(0.95f, 0.72f, 0.28f, 0.75f));
                    },
                    [this]() {
                        CardAnimEffects::playPilePulse(drawPileBtn_, vfxLayer_, Vec2(64.0f, 72.0f),
                                                       Color4F(0.98f, 0.85f, 0.34f, 0.90f), "洗牌完毕");
                    });
            }
            break;
        case NetVisualEventKind::CardUpgradedInCombat:
            if (ev.playerId == myId) {
                const auto zone = static_cast<CardZone>(ev.intA);
                if (zone == CardZone::Hand && handView_) {
                    if (auto* cn = handView_->findCardNode(ev.cardUid)) {
                        cn->playUpgradeEffect(static_cast<float>(ev.intB) * (fast ? 0.035f : 0.06f));
                    }
                } else if (ev.intB == 0 && vfxLayer_) {
                    if (zone == CardZone::DrawPile) {
                        CardAnimEffects::playPilePulse(drawPileBtn_, vfxLayer_, Vec2(64.0f, 72.0f),
                                                       Color4F(1.0f, 0.88f, 0.32f, 0.92f), "+升级");
                    } else if (zone == CardZone::DiscardPile) {
                        CardAnimEffects::playPilePulse(discardPileBtn_, vfxLayer_, Vec2(1216.0f, 72.0f),
                                                       Color4F(1.0f, 0.88f, 0.32f, 0.92f), "+升级");
                    }
                }
            }
            break;
        case NetVisualEventKind::MonsterAttackAnim:
            if (auto* mn = findMonsterNode(ev.targetMonster)) {
                const auto itype = static_cast<IntentType>(ev.intA);
                if (ev.intB > 0) {
                    const bool heavy = (ev.intB >= 2) || (itype == IntentType::AttackDebuff) || (itype == IntentType::AttackBuff);
                    mn->playAttackAction(false, heavy, ev.intB);
                } else {
                    const bool isDebuff = (itype == IntentType::Debuff) || (itype == IntentType::StrongDebuff);
                    const bool isBuff = (itype == IntentType::Buff) || (itype == IntentType::DefendBuff);
                    mn->playCastAction(isBuff, isDebuff);
                }
            }
            break;
        case NetVisualEventKind::DamageDealt: {
            const bool blockBroken = (ev.intB > 0 && ev.intA > 0);
            if (blockBroken) AudioManager::instance().playSfx("block_break");
            Player* actor = engine ? engine->findPlayer(ev.playerId) : nullptr;
            const std::string heroVfx = actor ? heroSlashVfxKey(actor->characterClass) : std::string("vfx_slash_fire");
            if (ev.boolA) {
                if (ev.intA > 0) AudioManager::instance().playSfx("hit_player");
                if (auto* hNode = findHeroNode(ev.playerId)) {
                    hNode->playHitEffect(ev.intA, ev.intB, blockBroken, "vfx_monster_claw");
                }
                if (ev.intA >= 8) shakeScreen(7.0f);
            } else if (auto* mn = findMonsterNode(ev.targetMonster)) {
                if (ev.intA > 0) AudioManager::instance().playSfx("hit_enemy");
                mn->playHitEffect(ev.intA, ev.intB, blockBroken, heroVfx);
                if (ev.intA >= 10) shakeScreen(5.0f);
            }
            break;
        }
        case NetVisualEventKind::BlockGained:
            if (ev.intA > 0) AudioManager::instance().playSfx("block_gain");
            if (ev.boolA) {
                if (auto* hNode = findHeroNode(ev.playerId)) hNode->playBlockGainEffect(ev.intA);
            } else if (auto* mn = findMonsterNode(ev.targetMonster)) {
                mn->playBlockGainEffect(ev.intA);
            }
            break;
        case NetVisualEventKind::BlockCleared:
            if (ev.boolA) {
                if (auto* hNode = findHeroNode(ev.playerId)) hNode->playBlockBreakEffect(false);
            } else if (auto* mn = findMonsterNode(ev.targetMonster)) {
                mn->playBlockBreakEffect(false);
            }
            break;
        case NetVisualEventKind::Healed:
            if (ev.intA > 0) AudioManager::instance().playSfx("heal");
            if (ev.boolA) {
                if (auto* hNode = findHeroNode(ev.playerId)) {
                    hNode->spawnFloatingText("+" + std::to_string(ev.intA) + " 生命", theme::kGreenText);
                }
            }
            break;
        case NetVisualEventKind::PowerChanged: {
            const auto pid = static_cast<PowerId>(ev.intA);
            const int delta = ev.intB;
            if ((delta > 0 || ((pid == PowerId::Strength || pid == PowerId::Dexterity) && delta < 0)) &&
                pid != PowerId::LoseStrengthEot && pid != PowerId::GainStrengthEot) {
                const bool debuff = isDebuffPower(pid) || delta < 0;
                AudioManager::instance().playSfx(debuff ? "debuff_apply" : "buff_apply");
                const std::string lbl = (delta > 0 ? "+" : "") + std::to_string(delta) + " " + powerNameCn(pid);
                if (ev.boolA) {
                    if (auto* hNode = findHeroNode(ev.playerId)) hNode->playPowerPulse(debuff, lbl);
                } else if (auto* mn = findMonsterNode(ev.targetMonster)) {
                    mn->playPowerPulse(debuff, lbl);
                }
            }
            break;
        }
        case NetVisualEventKind::MonsterDied:
            AudioManager::instance().playSfx("death_enemy");
            if (auto* mn = findMonsterNode(ev.targetMonster)) {
                mn->playDeathEffect();
            }
            break;
        case NetVisualEventKind::MonsterSpawned:
            rebuildMonsters();
            break;
        case NetVisualEventKind::PotionUsed:
            AudioManager::instance().playSfx("potion_use");
            if (ev.playerId != myId) {
                if (auto* hNode = findHeroNode(ev.playerId)) {
                    if (const auto* pdef = ContentDatabase::instance().findPotion(ev.strA)) {
                        hNode->spawnFloatingText("使用：" + pdef->name, theme::kBlueText, 16.0f, 36.0f);
                    }
                }
            }
            if (hudBar_) hudBar_->refresh();
            break;
        case NetVisualEventKind::PlayerTurnReady:
            if (ev.playerId != myId) {
                if (auto* hNode = findHeroNode(ev.playerId)) {
                    hNode->spawnFloatingText(ev.boolA ? "[已结束]" : "取消结束",
                                             ev.boolA ? theme::kGreenText : theme::kGoldText, 16.0f, 36.0f);
                }
            }
            syncCoopPartyStatusAndEndTurn();
            break;
        case NetVisualEventKind::PlayerDowned:
            if (auto* hNode = findHeroNode(ev.playerId)) {
                hNode->spawnFloatingText("已倒地", theme::kRedText, 22.0f, 26.0f);
            }
            syncCoopPartyStatusAndEndTurn();
            break;
        case NetVisualEventKind::PlayerRevived:
            if (auto* hNode = findHeroNode(ev.playerId)) {
                hNode->spawnFloatingText("复活 +" + std::to_string(ev.intA), theme::kGreenText, 22.0f, 26.0f);
            }
            syncCoopPartyStatusAndEndTurn();
            break;
        case NetVisualEventKind::CardChoiceRequested:
            ensureLocalCardChoiceOverlay();
            syncCoopPartyStatusAndEndTurn();
            break;
        case NetVisualEventKind::CardChoiceResolved:
            syncCoopPartyStatusAndEndTurn();
            break;
        case NetVisualEventKind::CombatEnded:
            AudioManager::instance().playBgm(ev.boolA ? "bgm_victory" : "bgm_defeat", false);
            showTurnBanner(ev.boolA ? "战斗胜利！" : "队伍覆灭...", ev.boolA ? theme::kGoldText : theme::kRedText);
            break;
        case NetVisualEventKind::RelicTriggered:
            break;
    }
}

void CombatScene::openCoopCombatRewards() {
    auto& runRef = SceneNavigator::instance().run();
    if (runRef.phase() != RunPhase::PostCombatReward || getChildByName("modal_overlay")) {
        return;
    }
    combatEndHandled_ = true;
    cancelSelection();
    if (hudBar_) hudBar_->refresh();
    auto* ov = RewardOverlay::create(
        runRef,
        [&runRef]() {
            if (!runRef.isMultiplayer()) {
                runRef.completeNonCombatRoomAndOpenMap();
                SceneNavigator::instance().gotoMap();
            }
        },
        [this]() {
            if (hudBar_) hudBar_->refresh();
        });
    ov->setName("modal_overlay");
    addChild(ov, 50);
    SceneNavigator::instance().setOnCoopStateUpdated([this, ov]() {
        if (hudBar_) hudBar_->refresh();
        if (ov) ov->refresh();
    });
}

void CombatScene::syncAllNodes() {
    auto& runRef = SceneNavigator::instance().run();
    auto* engine = runRef.combat();
    if (!engine) return;

    const PlayerId myId = runRef.localPlayerId();
    const Player& myP = runRef.localPlayer();

    for (const auto& pr : heroNodes_) {
        if (const Player* pl = engine->findPlayer(pr.first)) {
            pr.second->syncHero(*pl);
        }
    }
    for (const auto& pr : heroReadyLabels_) {
        const Player* pl = engine->findPlayer(pr.first);
        if (!pl || !pl->isAlive()) {
            pr.second->setString(pl ? "[已倒地]" : "");
            pr.second->setColor(theme::kRedText);
        } else if (engine->hasPendingCardChoice(pr.first)) {
            pr.second->setString("[选牌中]");
            pr.second->setColor(theme::kGoldText);
        } else if (engine->isPlayerTurnForcedEnded(pr.first)) {
            pr.second->setString("[强制结束]");
            pr.second->setColor(theme::kRedText);
        } else if (engine->isPlayerTurnReady(pr.first)) {
            pr.second->setString("[已结束]");
            pr.second->setColor(theme::kGreenText);
        } else {
            pr.second->setString("");
        }
    }
    if (runRef.isMultiplayer()) {
        syncCoopPartyStatusAndEndTurn();
    }

    if (endTurnBtn_) {
        const bool isCoop = runRef.isMultiplayer();
        const bool meReady = engine->isPlayerTurnReady(myId);
        const bool forcedEnd = engine->isPlayerTurnForcedEnded(myId);
        const bool canToggleEnd = myP.isAlive() && !engine->isCombatOver() &&
                                  !engine->hasPendingCardChoice(myId) && !forcedEnd &&
                                  (engine->phase() == CombatPhase::PlayerInput ||
                                   (isCoop && engine->phase() == CombatPhase::WaitingForCardChoice));
        endTurnBtn_->setEnabled(canToggleEnd);
        endTurnBtn_->setOpacity(canToggleEnd ? 255 : 130);
        if (auto* lbl = dynamic_cast<Label*>(endTurnBtn_->getChildByName("btn_label"))) {
            if (isCoop) {
                const std::string prog = std::to_string(engine->livingReadyCount()) + "/" + std::to_string(engine->livingPlayerCount());
                lbl->setString(meReady ? ("取消结束 (" + prog + ")") : ("结束回合 (" + prog + ")"));
                lbl->setColor(meReady ? theme::kGoldText : theme::kCreamText);
            } else {
                lbl->setString("结束回合");
                lbl->setColor(theme::kCreamText);
            }
        }
        if (turnHintLabel_ && !activeCardUid_.isValid() && pendingPotionSlot_ < 0) {
            if (forcedEnd) {
                turnHintLabel_->setString("时间扭曲已触发：本回合强制结束！");
                turnHintLabel_->setColor(theme::kRedText);
            } else if (engine->isRestrictedByVelvetChoker(myId)) {
                turnHintLabel_->setString("天鹅绒颈圈：本回合已达 6/6 张出牌上限！");
                turnHintLabel_->setColor(theme::kRedText);
            } else if (engine->isRestrictedByRinging(myId)) {
                turnHintLabel_->setString("耳鸣状态：本回合已达 1/1 张出牌上限！");
                turnHintLabel_->setColor(theme::kRedText);
            } else if (isCoop && engine->hasAnyPendingCardChoice() && !engine->hasPendingCardChoice(myId)) {
                const Player* waiter = engine->findPlayer(engine->pendingCardChoicePlayer());
                const std::string wName = waiter ? waiter->name() : "队友";
                turnHintLabel_->setString("等待队友 [" + wName + "] 选择卡牌...");
                turnHintLabel_->setColor(theme::kGoldText);
            } else if (isCoop && meReady && !forcedEnd) {
                turnHintLabel_->setString("你已结束回合（再次点击「取消结束」可继续出牌与用药水）");
                turnHintLabel_->setColor(theme::kGreenText);
            } else if (isCoop) {
                turnHintLabel_->setString("");
            }
        }
    }

    for (auto* mn : monsterNodes_) {
        if (const Monster* m = engine->findMonster(mn->monsterUid())) {
            mn->syncMonster(*m, myP);
        }
    }
    hudBar_->refresh();
    updateEnergyOrbVisual(myP.energy, myP.maxEnergy);
    updateHeroCompanionVisuals();
    lastEnergy_ = myP.energy;
    drawCountLabel_->setString(std::to_string(engine->drawPileOf(myId).size()));
    discardCountLabel_->setString(std::to_string(engine->discardPileOf(myId).size()));
    exhaustCountLabel_->setString(std::to_string(engine->exhaustPileOf(myId).size()));
    handView_->syncWithEngine(*engine, engine->findMonster(hoveredMonsterUid_), myId);
    refreshMonsterTargetHighlights();
    refreshHoverTooltip();
}

bool CombatScene::hasBlockingOverlay() const {
    return getChildByName("modal_overlay") != nullptr || getChildByName("pause_overlay") != nullptr;
}

bool CombatScene::isSingleEnemyTargetingActive() const {
    if (hasBlockingOverlay()) return false;
    auto* engine = SceneNavigator::instance().run().combat();
    if (!engine || engine->isCombatOver()) return false;
    if (pendingPotionSlot_ >= 0) return true;
    if (activeCardUid_.isValid()) {
        const PlayerId myId = SceneNavigator::instance().run().localPlayerId();
        const Player& myP = SceneNavigator::instance().run().localPlayer();
        if (const CardInstance* c = engine->findCardInHand(myId, activeCardUid_)) {
            return engine->effectiveCardTargetFor(myP, *c) == TargetType::SingleEnemy;
        }
    }
    return false;
}

void CombatScene::refreshMonsterTargetHighlights() {
    const bool show = isSingleEnemyTargetingActive() && hoveredMonsterUid_.isValid();
    for (auto* mn : monsterNodes_) {
        mn->setTargetedHighlight(show && mn->monsterUid() == hoveredMonsterUid_);
    }
}

void CombatScene::updateEnergyOrbVisual(int current, int max) {
    if (energyLabel_) {
        energyLabel_->setString(std::to_string(current) + "/" + std::to_string(max));
        energyLabel_->setColor(current == 0 ? theme::kRedText : Color3B::WHITE);
    }
    const bool depleted = (current <= 0);
    if (energyGlow_) {
        energyGlow_->setVisible(!depleted);
    }
    const Color3B tint = depleted ? Color3B(118, 108, 118) : Color3B::WHITE;
    if (energyBg_) energyBg_->setColor(tint);
    if (energySwirl_) energySwirl_->setOpacity(depleted ? 95 : 255);
    if (energySwirl2_) energySwirl2_->setOpacity(depleted ? 60 : 145);
    if (energyRing_) energyRing_->setColor(depleted ? Color3B(175, 165, 175) : Color3B::WHITE);
}

void CombatScene::updateHeroCompanionVisuals() {
    auto* engine = SceneNavigator::instance().run().combat();
    if (!engine) return;
    const auto& pl = SceneNavigator::instance().run().localPlayer();

    if (starHudRoot_ && starLabel_) {
        const bool showStars = (pl.characterClass == CharacterClass::Regent) || (pl.stars > 0);
        starHudRoot_->setVisible(showStars);
        if (showStars) {
            starLabel_->setString(std::to_string(pl.stars));
        }
    }
    if (ostyRoot_ && ostyHpBar_ && ostyHpLabel_ && ostySprite_) {
        const bool showOsty = (pl.ostyHp > 0 && pl.ostyMaxHp > 0);
        ostyRoot_->setVisible(showOsty);
        if (showOsty) {
            const float pct = std::clamp(100.0f * static_cast<float>(pl.ostyHp) / static_cast<float>(pl.ostyMaxHp), 0.0f, 100.0f);
            ostyHpBar_->setPercentage(pct);
            ostyHpLabel_->setString(std::to_string(pl.ostyHp) + "/" + std::to_string(pl.ostyMaxHp));
            ostySprite_->setOpacity(255);
        }
    }
}

void CombatScene::refreshHoverTooltip() {
    if (!tooltip_) return;
    auto* engine = SceneNavigator::instance().run().combat();
    if (!engine || engine->isCombatOver() || draggingCard_ || hasBlockingOverlay() ||
        !SceneNavigator::instance().settings().showHoverTooltip) {
        tooltip_->hide();
        return;
    }
    const MonsterInstanceId targetMid = inspectedMonsterUid_.isValid() ? inspectedMonsterUid_ : hoveredMonsterUid_;
    if (targetMid.isValid()) {
        if (const Monster* m = engine->findMonster(targetMid)) {
            if (auto* mn = findMonsterNode(targetMid)) {
                if (m->isAlive() && mn->isVisible()) {
                    tooltip_->showForMonster(*m, SceneNavigator::instance().run().localPlayer(), mn->getPosition());
                    return;
                }
            }
        }
        if (inspectedMonsterUid_ == targetMid) inspectedMonsterUid_ = MonsterInstanceId::invalid();
    }
    const PlayerId targetPid = inspectedHeroId_.isValid() ? inspectedHeroId_ : hoveredHeroId_;
    if (targetPid.isValid()) {
        if (const Player* pl = engine->findPlayer(targetPid)) {
            if (auto* hn = findHeroNode(targetPid)) {
                tooltip_->showForHero(*pl, hn->getPosition());
                return;
            }
        }
        if (inspectedHeroId_ == targetPid) inspectedHeroId_ = PlayerId::invalid();
    }
    tooltip_->hide();
}

void CombatScene::update(float dt) {
    auto& run = SceneNavigator::instance().run();
    if (!run.isMultiplayer() && getChildByName("pause_overlay")) {
        return;
    }

    const float speedScale = SceneNavigator::instance().settings().fastMode ? 2.0f : 1.0f;
    handView_->setFastMode(SceneNavigator::instance().settings().fastMode);
    handView_->updateLayout(dt);

    if (run.isMultiplayer()) {
        const std::uint64_t noticeSeq = SceneNavigator::instance().coopNoticeSeq();
        if (noticeSeq != lastObservedNoticeSeq_) {
            lastObservedNoticeSeq_ = noticeSeq;
            const std::string& txt = SceneNavigator::instance().coopNoticeText();
            if (!txt.empty()) {
                spawnRejectHint(Vec2(640.0f, 360.0f), txt);
                if (turnHintLabel_) {
                    turnHintLabel_->setString(txt);
                    turnHintLabel_->setColor(theme::kRedText);
                }
            }
        }

        auto drained = SceneNavigator::instance().drainCoopVisualEvents();
        for (auto& ev : drained) {
            coopVisualQueue_.push_back(std::move(ev));
        }

        const bool verChanged = (run.stateVersion() != lastObservedStateVersion_);
        if (verChanged) {
            lastObservedStateVersion_ = run.stateVersion();
            syncCoopPartyStatusAndEndTurn();
            if (!isCoopVisualPlaybackBusy()) {
                syncAllNodes();
                ensureLocalCardChoiceOverlay();
            }
        }

        if (coopVisualTimer_ > 0.0f) {
            coopVisualTimer_ -= dt * speedScale;
        }
        while (coopVisualTimer_ <= 0.0f && !coopVisualQueue_.empty()) {
            coopVisualPlaybackActive_ = true;
            NetVisualEvent ev = std::move(coopVisualQueue_.front());
            coopVisualQueue_.pop_front();
            playCoopVisualEvent(ev);
            if (ev.delaySec > 0.0f) {
                coopVisualTimer_ = ev.delaySec;
                break;
            }
        }

        const bool nowBusy = isCoopVisualPlaybackBusy();
        if (coopVisualPlaybackActive_ && !nowBusy) {
            coopVisualPlaybackActive_ = false;
            if (run.phase() == RunPhase::PostCombatReward) {
                openCoopCombatRewards();
            } else if (run.phase() != RunPhase::InCombat) {
                combatEndHandled_ = true;
                SceneNavigator::instance().completeDeferredCombatEndTransition();
            } else {
                syncAllNodes();
                ensureLocalCardChoiceOverlay();
            }
        } else if (!nowBusy && run.phase() != RunPhase::InCombat && !combatEndHandled_ &&
                   !SceneNavigator::instance().isSceneTransitioning()) {
            if (run.phase() == RunPhase::PostCombatReward) {
                openCoopCombatRewards();
            } else {
                combatEndHandled_ = true;
                SceneNavigator::instance().completeDeferredCombatEndTransition();
            }
        }
        return;
    }

    auto* engine = run.combat();
    if (!engine) return;

    const bool busy = engine->stepVisual(dt * speedScale);
    if (wasResolvingActions_ && !busy) {
        syncAllNodes();
    }
    wasResolvingActions_ = busy;

    if (engine->isCombatOver() && !combatEndHandled_) {
        combatEndHandled_ = true;
        cancelSelection();
        const bool victory = engine->isVictory();
        AudioManager::instance().playBgm(victory ? "bgm_victory" : "bgm_defeat", false);
        if (run.phase() == RunPhase::InCombat) {
            run.finishCombat(victory);
        }

        if (!victory || run.phase() == RunPhase::Victory) {
            runAction(Sequence::create(
                DelayTime::create(0.75f),
                CallFunc::create([victory]() {
                    SceneNavigator::instance().gotoGameOver(victory);
                }),
                nullptr));
        } else {
            SceneNavigator::instance().saveRun();
            runAction(Sequence::create(
                DelayTime::create(0.55f),
                CallFunc::create([this, &run]() {
                    if (run.phase() != RunPhase::PostCombatReward || getChildByName("modal_overlay")) {
                        return;
                    }
                    hudBar_->refresh();
                    auto* ov = RewardOverlay::create(
                        run,
                        [&run]() {
                            run.completeNonCombatRoomAndOpenMap();
                            SceneNavigator::instance().gotoMap();
                        },
                        [this]() {
                            hudBar_->refresh();
                            SceneNavigator::instance().saveRun();
                        });
                    ov->setName("modal_overlay");
                    addChild(ov, 50);
                    if (run.isMultiplayer()) {
                        SceneNavigator::instance().setOnCoopStateUpdated([this, ov]() {
                            if (hudBar_) hudBar_->refresh();
                            if (ov) ov->refresh();
                        });
                    }
                }),
                nullptr));
        }
    }
}

void CombatScene::onPotionSlotClicked(int slot) {
    auto& runRef = SceneNavigator::instance().run();
    auto* engine = runRef.combat();
    const PlayerId myId = runRef.localPlayerId();
    const Player& myP = runRef.localPlayer();
    if (!engine || engine->isCombatOver() || engine->hasPendingCardChoice(myId)) return;
    if (runRef.isMultiplayer() && isCoopVisualPlaybackBusy()) {
        spawnRejectHint(Vec2(640.0f, 360.0f), "正在结算动画，请稍候...");
        return;
    }
    if (engine->isPlayerTurnReady(myId)) {
        if (turnHintLabel_) {
            turnHintLabel_->setString("你已结束回合，点击「取消结束」后可使用药水");
            turnHintLabel_->setColor(theme::kRedText);
        }
        return;
    }
    if (slot < 0 || slot >= static_cast<int>(myP.potions.size())) return;

    const std::string pid = myP.potions[static_cast<std::size_t>(slot)].defId;
    const auto* def = ContentDatabase::instance().findPotion(pid);
    if (!def) return;

    if (def->target == TargetType::None) {
        turnHintLabel_->setString(def->name + " 为被动药水（致命伤害时自动触发）");
        return;
    }
    if (def->target == TargetType::Self) {
        if (runRef.isMultiplayer()) {
            GameCommand cmd;
            cmd.type = CommandType::UsePotion;
            cmd.slotIndex = slot;
            cmd.targetAlly = myId;
            SceneNavigator::instance().submitGameCommand(cmd);
        } else {
            engine->usePotion(slot, MonsterInstanceId::invalid());
        }
        cancelSelection();
        return;
    }
    // SingleEnemy potion: enter targeting mode
    cancelSelection();
    pendingPotionSlot_ = slot;
    if (cancelTargetBtn_) cancelTargetBtn_->setVisible(true);
    refreshMonsterTargetHighlights();
    turnHintLabel_->setString("请选择要使用【" + def->name + "】的目标敌人（点空白或取消返回）");
    turnHintLabel_->setColor(theme::kGoldText);
}

void CombatScene::cancelSelection() {
    if (hudBar_) hudBar_->hidePotionPopup();
    activeCardUid_ = CardInstanceId::invalid();
    tappedPreviewCardUid_ = CardInstanceId::invalid();
    draggingCard_ = false;
    pendingPotionSlot_ = -1;
    if (cancelTargetBtn_) cancelTargetBtn_->setVisible(false);
    handView_->clearDrag();
    handView_->setSelectedCard(CardInstanceId::invalid());
    arrow_->hide();
    turnHintLabel_->setString("");
    refreshMonsterTargetHighlights();
    refreshHoverTooltip();
}

void CombatScene::showTurnBanner(const std::string& text, const Color3B& color) {
    auto* banner = Node::create();
    banner->setPosition(Vec2(640.0f, 520.0f));
    banner->setCascadeOpacityEnabled(true);
    banner->setOpacity(0);

    auto* strip = DrawNode::create();
    strip->drawSolidRect(Vec2(-240.0f, -28.0f), Vec2(240.0f, 28.0f), Color4F(0.05f, 0.06f, 0.10f, 0.84f));
    strip->drawLine(Vec2(-260.0f, 28.0f), Vec2(260.0f, 28.0f), Color4F(0.85f, 0.72f, 0.36f, 0.85f));
    strip->drawLine(Vec2(-260.0f, -28.0f), Vec2(260.0f, -28.0f), Color4F(0.85f, 0.72f, 0.36f, 0.85f));
    banner->addChild(strip, 0);

    auto* lbl = UiTheme::makeLabel(text, 32.0f, color);
    banner->addChild(lbl, 1);

    banner->setScaleX(0.65f);
    addChild(banner, 30);
    banner->runAction(Sequence::create(
        Spawn::create(FadeIn::create(0.14f), EaseBackOut::create(ScaleTo::create(0.18f, 1.0f)), nullptr),
        DelayTime::create(0.48f),
        FadeOut::create(0.32f),
        RemoveSelf::create(),
        nullptr));
}

void CombatScene::playEnergyRejectPulse() {
    if (!energyOrbRoot_) return;
    const Vec2 home(96.0f, 212.0f);
    energyOrbRoot_->stopActionByTag(9301);
    energyOrbRoot_->setPosition(home);
    energyOrbRoot_->setScale(1.0f);
    auto* act = Sequence::create(
        ScaleTo::create(0.05f, 1.22f),
        MoveTo::create(0.03f, home + Vec2(-6.0f, 0.0f)),
        MoveTo::create(0.03f, home + Vec2(6.0f, 0.0f)),
        MoveTo::create(0.03f, home),
        ScaleTo::create(0.12f, 1.0f),
        nullptr);
    act->setTag(9301);
    energyOrbRoot_->runAction(act);
    if (energyLabel_) {
        energyLabel_->stopAllActions();
        energyLabel_->setScale(1.0f);
        energyLabel_->runAction(Sequence::create(
            ScaleTo::create(0.06f, 1.32f),
            EaseBackOut::create(ScaleTo::create(0.14f, 1.0f)),
            nullptr));
    }
}

void CombatScene::spawnRejectHint(const Vec2& worldPos, const std::string& reason) {
    if (!vfxLayer_) return;
    const Vec2 clamped(std::clamp(worldPos.x, 120.0f, 1160.0f), std::clamp(worldPos.y, 180.0f, 520.0f));
    auto* pill = Node::create();
    pill->setPosition(clamped);
    pill->setCascadeOpacityEnabled(true);

    auto* lbl = UiTheme::makeLabel(reason, 18.0f, Color3B(255, 92, 92));
    const float w = std::max(140.0f, lbl->getContentSize().width + 26.0f);
    auto* bg = DrawNode::create();
    bg->drawSolidRect(Vec2(-w * 0.5f, -16.0f), Vec2(w * 0.5f, 16.0f), Color4F(0.14f, 0.03f, 0.05f, 0.90f));
    bg->drawRect(Vec2(-w * 0.5f, -16.0f), Vec2(w * 0.5f, 16.0f), Color4F(0.95f, 0.28f, 0.28f, 0.92f));
    pill->addChild(bg, 0);
    pill->addChild(lbl, 1);

    vfxLayer_->addChild(pill, 25);
    pill->runAction(Sequence::create(
        Spawn::create(MoveBy::create(0.85f, Vec2(0.0f, 36.0f)),
                      Sequence::create(DelayTime::create(0.45f), FadeOut::create(0.40f), nullptr),
                      nullptr),
        RemoveSelf::create(),
        nullptr));
}

void CombatScene::animateCardCast(CardInstanceId uid, MonsterInstanceId target) {
    auto* engine = SceneNavigator::instance().run().combat();
    const PlayerId myId = SceneNavigator::instance().run().localPlayerId();
    if (!engine || !vfxLayer_ || !handView_) return;
    if (!engine->canPlayCardAs(myId, uid, target)) return;

    const CardInstance* c = engine->findCardInHand(myId, uid);
    if (!c) return;
    const auto* def = c->def();
    const bool isExhaust = c->isExhaust();
    const bool isPower = def && (def->type == CardType::Power);

    Vec2 destPos(640.0f, 410.0f);
    if (target.isValid()) {
        if (auto* mn = findMonsterNode(target)) {
            destPos = mn->getPosition() + Vec2(0.0f, 105.0f);
        }
    }
    handView_->animateAndDetachPlayedCard(
        uid, destPos, isExhaust, isPower, vfxLayer_,
        [this, isExhaust]() {
            if (!vfxLayer_) return;
            if (isExhaust) {
                CardAnimEffects::playPilePulse(exhaustPileBtn_, vfxLayer_, Vec2(1216.0f, 142.0f),
                                               Color4F(0.96f, 0.36f, 0.24f, 0.88f));
            } else {
                CardAnimEffects::playPilePulse(discardPileBtn_, vfxLayer_, Vec2(1216.0f, 72.0f),
                                               Color4F(0.92f, 0.66f, 0.28f, 0.85f));
            }
        });
}

bool CombatScene::tryPlayCard(CardInstanceId uid, MonsterInstanceId target, PlayerId targetAlly) {
    auto& runRef = SceneNavigator::instance().run();
    auto* engine = runRef.combat();
    const PlayerId myId = runRef.localPlayerId();
    auto reportReject = [this, engine, uid, myId](const std::string& msg) {
        const std::string text = msg.empty() ? "当前无法打出此牌！" : msg;
        if (turnHintLabel_) {
            turnHintLabel_->setString(text);
            turnHintLabel_->setColor(theme::kRedText);
        }
        Vec2 popupPos(640.0f, 340.0f);
        if (handView_) {
            if (auto* cn = handView_->findCardNode(uid)) {
                cn->playRejectAnimation();
                if (cn->getParent()) {
                    popupPos = cn->getParent()->convertToWorldSpace(cn->getPosition()) + Vec2(0.0f, 118.0f);
                }
            }
        }
        if (engine) {
            const Player* myP = engine->findPlayer(myId);
            if (const CardInstance* c = engine->findCardInHand(myId, uid); myP && c) {
                const int effCost = engine->effectiveCardCostFor(*myP, *c);
                if (c->isPlayableType() && !c->isXCost() && myP->energy < effCost &&
                    !engine->isRestrictedByRinging(myId) && !engine->isRestrictedByVelvetChoker(myId)) {
                    playEnergyRejectPulse();
                }
            }
        }
        spawnRejectHint(popupPos, text);
        AudioManager::instance().playSfx("ui_error");
    };

    if (!engine || engine->isCombatOver()) return false;
    if (runRef.isMultiplayer() && isCoopVisualPlaybackBusy()) {
        reportReject("正在结算动画，请稍候...");
        return false;
    }
    if (engine->hasPendingCardChoice(myId)) {
        reportReject("请先完成当前卡牌选择！");
        return false;
    }

    if (!runRef.isMultiplayer() && engine->phase() == CombatPhase::PlayerInput && !engine->actions().isIdle()) {
        engine->flushActions();
        syncAllNodes();
        if (engine->isCombatOver()) return false;
        if (engine->hasPendingCardChoice(myId)) {
            reportReject("请先完成当前卡牌选择！");
            return false;
        }
    }

    std::string reason;
    if (!engine->canPlayCardAs(myId, uid, target, targetAlly, &reason)) {
        reportReject(reason);
        return false;
    }
    if (runRef.isMultiplayer()) {
        GameCommand cmd;
        cmd.type = CommandType::PlayCard;
        cmd.cardUid = uid;
        cmd.targetMonster = target;
        cmd.targetAlly = targetAlly;
        return SceneNavigator::instance().submitGameCommand(cmd);
    }
    return engine->playCardAs(myId, uid, target, targetAlly);
}

void CombatScene::shakeScreen(float intensity) {
    if (!SceneNavigator::instance().settings().screenShake) return;
    arenaLayer_->stopAllActions();
    arenaLayer_->setPosition(Vec2::ZERO);
    arenaLayer_->runAction(Sequence::create(
        MoveTo::create(0.03f, Vec2(intensity, -intensity * 0.5f)),
        MoveTo::create(0.03f, Vec2(-intensity, intensity * 0.5f)),
        MoveTo::create(0.03f, Vec2(intensity * 0.5f, 0.0f)),
        MoveTo::create(0.03f, Vec2::ZERO),
        nullptr));
}

CombatantNode* CombatScene::findMonsterNode(MonsterInstanceId uid) const {
    for (auto* mn : monsterNodes_) {
        if (mn->monsterUid() == uid) return mn;
    }
    return nullptr;
}

CombatantNode* CombatScene::findHeroNode(PlayerId pid) const {
    for (const auto& pr : heroNodes_) {
        if (pr.first == pid) return pr.second;
    }
    return nullptr;
}

CombatantNode* CombatScene::hitTestMonster(const Vec2& worldPos) const {
    for (auto* mn : monsterNodes_) {
        if (mn->hitTestWorld(worldPos)) return mn;
    }
    return nullptr;
}

CombatantNode* CombatScene::hitTestAlly(const Vec2& worldPos) const {
    for (const auto& pr : heroNodes_) {
        if (pr.second && pr.second->hitTestWorld(worldPos)) return pr.second;
    }
    return nullptr;
}

} // namespace spire
