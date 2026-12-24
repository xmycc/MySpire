#include "scenes/RestScene.h"
#include "scenes/SceneNavigator.h"
#include "ui/CardAnimEffects.h"
#include "ui/DeckViewerOverlay.h"
#include "ui/TopHudBar.h"
#include "ui/UiTheme.h"

USING_NS_CC;

namespace spire {

Scene* RestScene::createScene() {
    return RestScene::create();
}

bool RestScene::init() {
    if (!Scene::init()) return false;

    auto& run = SceneNavigator::instance().run();
    const bool isCoop = run.isMultiplayer();
    const PlayerId myId = run.localPlayerId();

    auto* bg = UiTheme::makeSpriteOrFallback("images/bg/bg_campfire.png", Size(1280, 720), Color4B(28, 18, 16, 255));
    bg->setPosition(Vec2(640.0f, 360.0f));
    addChild(bg, 0);

    hud_ = TopHudBar::create(run);
    hud_->setOnDeckClicked([this]() {
        addChild(DeckViewerOverlay::create("当前牌组", SceneNavigator::instance().run().localDeck()), 30);
    });
    addChild(hud_, 20);

    auto* title = UiTheme::makeLabel("篝火营地", 36.0f, theme::kGoldText);
    title->setPosition(Vec2(640.0f, 595.0f));
    addChild(title, 2);

    const bool alreadyDone = run.hasPlayerTakenRestAction(myId);
    actionTaken_ = alreadyDone;

    const std::string initialMsg = alreadyDone
                                       ? (run.restSummaryForPlayer(myId).empty() ? "你已完成休整，随时可以继续前进。" : run.restSummaryForPlayer(myId))
                                       : "在温暖的火光旁休整或锻造卡牌";
    statusLbl_ = UiTheme::makeLabel(initialMsg, 20.0f, theme::kCreamText);
    statusLbl_->setPosition(Vec2(640.0f, 545.0f));
    addChild(statusLbl_, 2);

    const int healAmt = run.restHealAmountForPlayer(myId);
    restBtn_ = UiTheme::makeButton("休息 (回复 " + std::to_string(healAmt) + " 生命)", Size(290.0f, 58.0f), nullptr, true, 19.0f);
    smithBtn_ = UiTheme::makeButton("锻造 (升级 1 张卡牌)", Size(290.0f, 58.0f), nullptr, false, 19.0f);
    proceedBtn_ = UiTheme::makeButton(isCoop ? "准备前进" : "继续前进", Size(280.0f, 50.0f), []() {
        auto& r = SceneNavigator::instance().run();
        if (r.isMultiplayer()) {
            const bool meReady = r.isPlayerRoomReady(r.localPlayerId());
            GameCommand cmd;
            cmd.type = CommandType::RoomReady;
            cmd.readyFlag = !meReady;
            SceneNavigator::instance().submitGameCommand(cmd);
        } else {
            r.completeNonCombatRoomAndOpenMap();
            SceneNavigator::instance().gotoMap();
        }
    }, true, 19.0f);
    proceedBtn_->setPosition(Vec2(640.0f, 118.0f));
    proceedBtn_->setVisible(alreadyDone);
    addChild(proceedBtn_, 4);

    restBtn_->setPosition(Vec2(isCoop ? 320.0f : 455.0f, 440.0f));
    restBtn_->setEnabled(!alreadyDone);
    if (alreadyDone) restBtn_->setOpacity(130);
    restBtn_->addClickEventListener([this, healAmt, isCoop](Ref*) {
        if (actionTaken_) return;
        if (isCoop) {
            GameCommand cmd;
            cmd.type = CommandType::RestHeal;
            SceneNavigator::instance().submitGameCommand(cmd);
        } else {
            SceneNavigator::instance().run().applyRestHeal();
            markDoneUi("你安稳地休息了一会儿，回复了 " + std::to_string(healAmt) + " 点生命！");
        }
    });
    addChild(restBtn_, 4);

    smithBtn_->setPosition(Vec2(isCoop ? 640.0f : 825.0f, 440.0f));
    smithBtn_->setEnabled(!alreadyDone);
    if (alreadyDone) smithBtn_->setOpacity(130);
    smithBtn_->addClickEventListener([this, isCoop](Ref*) {
        if (actionTaken_) return;
        auto* ov = DeckViewerOverlay::create(
            "选择一张卡牌进行锻造升级",
            SceneNavigator::instance().run().localDeck(),
            DeckViewerMode::PickToUpgrade,
            [this, isCoop](CardInstanceId uid) {
                if (actionTaken_) return;
                if (isCoop) {
                    GameCommand cmd;
                    cmd.type = CommandType::RestSmith;
                    cmd.cardUid = uid;
                    SceneNavigator::instance().submitGameCommand(cmd);
                    return;
                }
                auto& r = SceneNavigator::instance().run();
                const CardInstance* beforePtr = r.findMasterDeckCard(uid);
                CardInstance beforeCopy = beforePtr ? *beforePtr : CardInstance{};
                if (r.upgradeCardInMasterDeck(uid)) {
                    const CardInstance* afterPtr = r.findMasterDeckCard(uid);
                    CardInstance afterCopy = afterPtr ? *afterPtr : beforeCopy;
                    markDoneUi("铁锤落下，卡牌已完成强化升级！");
                    if (beforePtr) {
                        CardAnimEffects::playCardUpgradeShowcase(
                            this, {{beforeCopy, afterCopy}}, nullptr, SceneNavigator::instance().settings().fastMode);
                    }
                }
            });
        ov->setName("modal_overlay");
        addChild(ov, 35);
    });
    addChild(smithBtn_, 4);

    ui::Button* mendBtn = nullptr;
    Label* partyRosterLbl = nullptr;
    auto targetAllyId = std::make_shared<PlayerId>(PlayerId::invalid());
    if (isCoop) {
        auto refreshMendTarget = [&run, myId, targetAllyId]() -> Player* {
            Player* bestAlly = nullptr;
            for (Player* p : run.partyPlayers()) {
                if (!p || p->uid == myId || !p->isAlive()) continue;
                if (!bestAlly || p->hp() < bestAlly->hp()) bestAlly = p;
            }
            *targetAllyId = bestAlly ? bestAlly->uid : PlayerId::invalid();
            return bestAlly;
        };
        Player* bestAlly = refreshMendTarget();
        const std::string mendTitle = bestAlly
                                          ? ("治疗队友\n(" + bestAlly->name() + " +30%)")
                                          : "治疗队友 (无可用目标)";
        mendBtn = UiTheme::makeButton(mendTitle, Size(290.0f, 58.0f), [this, targetAllyId]() {
            if (actionTaken_ || !targetAllyId->isValid()) return;
            GameCommand cmd;
            cmd.type = CommandType::RestMendAlly;
            cmd.targetAlly = *targetAllyId;
            SceneNavigator::instance().submitGameCommand(cmd);
        }, false, 16.5f);
        mendBtn->setPosition(Vec2(960.0f, 440.0f));
        const bool canMend = !alreadyDone && bestAlly != nullptr;
        mendBtn->setEnabled(canMend);
        if (!canMend) mendBtn->setOpacity(130);
        addChild(mendBtn, 4);

        partyRosterLbl = UiTheme::makeLabel("", 15.0f, theme::kCreamText, TextHAlignment::CENTER, 920.0f);
        partyRosterLbl->setPosition(Vec2(640.0f, 200.0f));
        addChild(partyRosterLbl, 4);

        auto updateCoopRoster = [this, &run, myId, mendBtn, partyRosterLbl, refreshMendTarget]() {
            if (hud_) hud_->refresh();
            const bool doneNow = run.hasPlayerTakenRestAction(myId);
            if (doneNow && !actionTaken_) {
                const std::string sum = run.restSummaryForPlayer(myId);
                markDoneUi(sum.empty() ? "休整完成！点击下方「准备前进」与队友同步出发。" : sum);
            } else if (doneNow && !run.restSummaryForPlayer(myId).empty() && statusLbl_) {
                statusLbl_->setString(run.restSummaryForPlayer(myId));
            }
            if (mendBtn) {
                Player* best = refreshMendTarget();
                if (auto* ml = dynamic_cast<Label*>(mendBtn->getChildByName("btn_label"))) {
                    ml->setString(best ? ("治疗队友\n(" + best->name() + " " + std::to_string(best->hp()) + "/" + std::to_string(best->maxHp()) + ")")
                                       : "治疗队友 (无可用目标)");
                }
                const bool canMend = !doneNow && best != nullptr;
                mendBtn->setEnabled(canMend);
                mendBtn->setOpacity(canMend ? 255 : 130);
            }
            if (partyRosterLbl) {
                std::string txt;
                for (const Player* p : run.partyPlayers()) {
                    if (!p) continue;
                    if (!txt.empty()) txt += "   |   ";
                    txt += p->name() + " " + std::to_string(p->hp()) + "/" + std::to_string(p->maxHp());
                    if (run.isPlayerRoomReady(p->uid)) txt += " [已准备]";
                    else if (run.hasPlayerTakenRestAction(p->uid)) txt += " [已休整]";
                    else txt += " [休整中]";
                }
                partyRosterLbl->setString(txt);
            }
            if (proceedBtn_) {
                const bool meReady = run.isPlayerRoomReady(myId);
                const std::string prog = std::to_string(run.roomReadyCount()) + "/" + std::to_string(run.requiredRoomReadyCount());
                if (auto* lbl = dynamic_cast<Label*>(proceedBtn_->getChildByName("btn_label"))) {
                    lbl->setString(meReady ? ("等待队友 (" + prog + ") · 取消") : ("准备前进 (" + prog + ")"));
                }
            }
        };
        updateCoopRoster();
        SceneNavigator::instance().setOnCoopStateUpdated(updateCoopRoster);
        auto lastVer = std::make_shared<std::uint64_t>(run.stateVersion());
        auto lastNotice = std::make_shared<std::uint64_t>(SceneNavigator::instance().coopNoticeSeq());
        auto exitTriggered = std::make_shared<bool>(false);
        schedule([this, &run, updateCoopRoster, lastVer, lastNotice, exitTriggered](float) {
            if (!run.isMultiplayer() || *exitTriggered || SceneNavigator::instance().isSceneTransitioning()) return;
            if (run.phase() != RunPhase::RestSite) {
                *exitTriggered = true;
                unschedule("rest_coop_dirty_sync");
                SceneNavigator::instance().enterCurrentRoom();
                return;
            }
            const std::uint64_t nseq = SceneNavigator::instance().coopNoticeSeq();
            if (nseq != *lastNotice) {
                *lastNotice = nseq;
                if (statusLbl_ && !SceneNavigator::instance().coopNoticeText().empty()) {
                    statusLbl_->setString(SceneNavigator::instance().coopNoticeText());
                    statusLbl_->setColor(theme::kRedText);
                }
            }
            if (run.stateVersion() != *lastVer) {
                *lastVer = run.stateVersion();
                updateCoopRoster();
            }
        }, "rest_coop_dirty_sync");
    }

    return true;
}

void RestScene::markDoneUi(const std::string& msg) {
    actionTaken_ = true;
    auto& run = SceneNavigator::instance().run();
    if (!run.isMultiplayer()) {
        run.setRestActionTaken(true);
    }
    if (hud_) hud_->refresh();
    if (statusLbl_) statusLbl_->setString(msg);
    if (restBtn_) {
        restBtn_->setEnabled(false);
        restBtn_->setOpacity(130);
    }
    if (smithBtn_) {
        smithBtn_->setEnabled(false);
        smithBtn_->setOpacity(130);
    }
    if (proceedBtn_) {
        proceedBtn_->setVisible(true);
        if (run.isMultiplayer()) {
            const std::string prog = std::to_string(run.roomReadyCount()) + "/" + std::to_string(run.requiredRoomReadyCount());
            if (auto* lbl = dynamic_cast<Label*>(proceedBtn_->getChildByName("btn_label"))) {
                lbl->setString("准备前进 (" + prog + ")");
            }
        }
    }
    SceneNavigator::instance().saveRun();
}

} // namespace spire
