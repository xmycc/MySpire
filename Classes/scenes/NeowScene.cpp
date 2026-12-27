#include "scenes/NeowScene.h"
#include "core/model/ContentDatabase.h"
#include "core/model/EventModel.h"
#include "scenes/SceneNavigator.h"
#include "ui/AchievementsOverlay.h"
#include "ui/AudioManager.h"
#include "ui/CardAnimEffects.h"
#include "ui/DeckViewerOverlay.h"
#include "ui/TopHudBar.h"
#include "ui/UiTheme.h"
#include <algorithm>
#include <vector>

USING_NS_CC;

namespace spire {

namespace {

bool fileExistsNeow(const std::string& path) {
    return FileUtils::getInstance()->isFileExist(path);
}

Color3B ancientTint(const std::string& id) {
    if (id == "orobas")    return Color3B(168, 232, 224);
    if (id == "pael")      return Color3B(220, 190, 245);
    if (id == "tezcatara") return Color3B(255, 200, 152);
    if (id == "darv")      return Color3B(200, 212, 240);
    if (id == "nonupeipe") return Color3B(245, 192, 218);
    if (id == "tanx")      return Color3B(255, 178, 172);
    if (id == "vakuu")     return Color3B(176, 168, 242);
    return Color3B::WHITE;
}

const char* ancientFallbackSubtitle(const std::string& id) {
    if (id == "neow")      return "复活的巨鲸古神";
    if (id == "orobas")    return "鳞光深渊古神";
    if (id == "pael")      return "万象面具古神";
    if (id == "tezcatara") return "熔火太阳古神";
    if (id == "darv")      return "星骸旅者古神";
    if (id == "nonupeipe") return "千丝织梦古神";
    if (id == "tanx")      return "血铁战意古神";
    if (id == "vakuu")     return "虚无低语古神";
    return "先古赐福";
}

std::string resolveAncientImagePath(const std::string& ancientId, const AncientDef* ancientDef, const EventDef* ev) {
    const std::string byId = "images/events/event_" + ancientId + ".png";
    if (!ancientId.empty() && fileExistsNeow(byId)) return byId;
    if (ev && !ev->image.empty()) {
        const std::string evPath = "images/events/" + ev->image + ".png";
        if (fileExistsNeow(evPath)) return evPath;
    }
    if (ancientDef && !ancientDef->fallbackImage.empty()) {
        const std::string fbPath = "images/events/" + ancientDef->fallbackImage + ".png";
        if (fileExistsNeow(fbPath)) return fbPath;
    }
    return "images/events/event_neow.png";
}

} // namespace

Scene* NeowScene::createScene() {
    return NeowScene::create();
}

bool NeowScene::init() {
    if (!Scene::init()) return false;

    auto& run = SceneNavigator::instance().run();

    auto* bg = UiTheme::makeSpriteOrFallback("images/bg/bg_event.png", Size(1280, 720), Color4B(12, 20, 32, 255));
    bg->setPosition(Vec2(640.0f, 360.0f));
    addChild(bg, 0);

    AudioManager::instance().onSceneEntered(RunPhase::NeowBlessing, run.currentActId(), false, false);

    auto* hud = TopHudBar::create(run);
    hud->setOnDeckClicked([this, &run]() {
        auto* ov = DeckViewerOverlay::create("当前牌组", run.localDeck());
        ov->setName("modal_overlay");
        addChild(ov, 30);
    });
    addChild(hud, 15);

    const std::string activeAncId = !run.activeAncientId().empty() ? run.activeAncientId() : std::string("neow");
    const AncientDef* anc = ContentDatabase::instance().findAncient(activeAncId);
    const EventDef* neow = run.activeEvent();
    if (!neow || neow->id != activeAncId) {
        if (const EventDef* matchedEv = ContentDatabase::instance().findEvent(activeAncId)) {
            neow = matchedEv;
        }
    }

    const std::string titleStr = anc ? anc->name : (neow ? neow->title : "涅奥的赐福");
    const std::string subtitleStr = (anc && !anc->subtitle.empty()) ? anc->subtitle : std::string(ancientFallbackSubtitle(activeAncId));
    const std::string bodyStr = (anc && !anc->quote.empty())
                                    ? anc->quote
                                    : (neow ? neow->body : "选择你的先古赐福。");
    const std::string imgPath = resolveAncientImagePath(activeAncId, anc, neow);

    std::vector<EventChoiceDef> choices;
    if (neow && neow->id == activeAncId && !neow->choices.empty()) {
        choices = neow->choices;
    } else if (anc && !anc->boons.empty()) {
        const bool isMp = run.isMultiplayer();
        for (const auto& boon : anc->boons) {
            if (boon.multiplayerOnly && !isMp) continue;
            if (boon.singlePlayerOnly && isMp) continue;
            EventChoiceDef ch;
            ch.id = boon.id;
            ch.label = boon.label;
            if (!boon.cost.empty()) {
                ch.label += " （代价：" + boon.cost + "）";
            }
            if (!boon.effect.empty()) {
                ch.effect = boon.effect;
            } else if (!boon.relicId.empty()) {
                ch.effect = "grant_specific_relic:" + boon.relicId;
            }
            choices.push_back(std::move(ch));
        }
    } else if (neow && !neow->choices.empty()) {
        choices = neow->choices;
    }

    bg->setColor(ancientTint(activeAncId));

    auto* artFrame = UiTheme::makePanel(Size(392.0f, 392.0f));
    artFrame->setPosition(Vec2(245.0f, 355.0f));
    addChild(artFrame, 2);

    auto* artSprite = UiTheme::makeSpriteOrFallback(imgPath, Size(360.0f, 360.0f),
                                                    Color4B(20, 26, 40, 255));
    artSprite->setPosition(artFrame->getPosition());
    artSprite->setColor(ancientTint(activeAncId));
    const Size artSz = artSprite->getContentSize();
    if (artSz.width > 1.0f && artSz.height > 1.0f) {
        const float fit = std::min(360.0f / artSz.width, 360.0f / artSz.height);
        artSprite->setScale(fit);
    }
    addChild(artSprite, 3);

    auto* actBadge = UiTheme::makeLabel(std::string(actIdNameCn(run.currentActId())) + "  ·  进阶 A" + std::to_string(run.ascensionLevel()),
                                        14.5f, theme::kGoldText);
    actBadge->setPosition(Vec2(245.0f, 136.0f));
    addChild(actBadge, 3);

    auto* panel = UiTheme::makePanel(Size(684.0f, 544.0f));
    panel->setPosition(Vec2(845.0f, 344.0f));
    addChild(panel, 2);

    auto* title = UiTheme::makeLabel(titleStr, 30.0f, theme::kGoldText);
    title->setDimensions(600.0f, 38.0f);
    title->setHorizontalAlignment(TextHAlignment::CENTER);
    title->setVerticalAlignment(TextVAlignment::CENTER);
    title->setOverflow(Label::Overflow::SHRINK);
    title->setPosition(Vec2(845.0f, 582.0f));
    addChild(title, 3);

    auto* subtitle = UiTheme::makeLabel(subtitleStr, 14.0f, theme::kMutedText);
    subtitle->setDimensions(580.0f, 22.0f);
    subtitle->setHorizontalAlignment(TextHAlignment::CENTER);
    subtitle->setVerticalAlignment(TextVAlignment::CENTER);
    subtitle->setOverflow(Label::Overflow::SHRINK);
    subtitle->setPosition(Vec2(845.0f, 554.0f));
    addChild(subtitle, 3);

    auto* body = UiTheme::makeLabel(bodyStr, 17.5f, theme::kCreamText, TextHAlignment::LEFT, 604.0f);
    body->setAnchorPoint(Vec2(0.5f, 1.0f));
    body->setDimensions(604.0f, 84.0f);
    body->setVerticalAlignment(TextVAlignment::TOP);
    body->setOverflow(Label::Overflow::SHRINK);
    body->setPosition(Vec2(845.0f, 536.0f));
    addChild(body, 3);

    auto* choiceContainer = Node::create();
    addChild(choiceContainer, 4);

    auto* waitLabel = UiTheme::makeLabel("", 18.0f, theme::kGreenText, TextHAlignment::CENTER, 600.0f);
    waitLabel->setPosition(Vec2(845.0f, 240.0f));
    waitLabel->setVisible(false);
    addChild(waitLabel, 4);

    Label* coopRosterLbl = nullptr;
    Label* coopNoticeLbl = nullptr;
    if (run.isMultiplayer()) {
        coopRosterLbl = UiTheme::makeLabel("", 14.0f, theme::kCreamText, TextHAlignment::CENTER, 610.0f);
        coopRosterLbl->setPosition(Vec2(845.0f, 102.0f));
        addChild(coopRosterLbl, 5);

        coopNoticeLbl = UiTheme::makeLabel("", 14.0f, theme::kRedText, TextHAlignment::CENTER, 610.0f);
        coopNoticeLbl->setPosition(Vec2(845.0f, 134.0f));
        addChild(coopNoticeLbl, 5);
    }

    auto refreshCoop = [&run, hud, choiceContainer, waitLabel, coopRosterLbl]() {
        if (hud) hud->refresh();
        if (!run.isMultiplayer()) return;
        const bool chosen = run.hasPlayerResolvedEvent(run.localPlayerId());
        if (chosen) {
            choiceContainer->setVisible(false);
            waitLabel->setVisible(true);
            const std::string& sum = run.eventSummaryForPlayer(run.localPlayerId());
            std::string txt = sum.empty() ? "已选择赐福！" : sum;
            txt += "\n等待队友完成 (" + std::to_string(run.roomReadyCount()) + "/" +
                   std::to_string(run.requiredRoomReadyCount()) + ")...";
            waitLabel->setString(txt);
        }
        if (coopRosterLbl) {
            std::string roster;
            for (const Player* p : run.partyPlayers()) {
                if (!p) continue;
                if (!roster.empty()) roster += "   |   ";
                const bool done = run.hasPlayerResolvedEvent(p->uid) || run.isPlayerRoomReady(p->uid);
                roster += p->name() + (done ? " [已选]" : " [选择中]");
            }
            coopRosterLbl->setString(roster);
        }
    };

    if (run.isMultiplayer()) {
        SceneNavigator::instance().setOnCoopStateUpdated(refreshCoop);
        auto lastVer = std::make_shared<std::uint64_t>(run.stateVersion());
        auto lastNotice = std::make_shared<std::uint64_t>(SceneNavigator::instance().coopNoticeSeq());
        auto exitTriggered = std::make_shared<bool>(false);
        schedule([this, &run, refreshCoop, coopNoticeLbl, lastVer, lastNotice, exitTriggered](float) {
            if (!run.isMultiplayer() || *exitTriggered || SceneNavigator::instance().isSceneTransitioning()) return;
            if (run.phase() != RunPhase::NeowBlessing) {
                *exitTriggered = true;
                unschedule("neow_coop_dirty_sync");
                SceneNavigator::instance().enterCurrentRoom();
                return;
            }
            const std::uint64_t nseq = SceneNavigator::instance().coopNoticeSeq();
            if (nseq != *lastNotice) {
                *lastNotice = nseq;
                if (coopNoticeLbl) coopNoticeLbl->setString(SceneNavigator::instance().coopNoticeText());
            }
            if (run.stateVersion() != *lastVer) {
                *lastVer = run.stateVersion();
                refreshCoop();
            }
        }, "neow_coop_dirty_sync");
    }

    if (!choices.empty()) {
        const float bodyBottom = 536.0f - std::clamp(body->getContentSize().height, 44.0f, 84.0f);
        const float topArea = bodyBottom - 14.0f;
        const float bottomArea = run.isMultiplayer() ? 156.0f : 92.0f;
        const int count = static_cast<int>(choices.size());
        const float avail = std::max(120.0f, topArea - bottomArea);
        const float step = std::min(60.0f, std::max(40.0f, avail / std::max(1, count)));
        const float btnH = std::min(48.0f, step - 6.0f);
        const float fontSz = (count >= 6) ? 14.5f : 16.0f;
        float y = topArea - btnH * 0.5f;
        for (const auto& ch : choices) {
            auto* btn = UiTheme::makeButton(ch.label, Size(612.0f, btnH), [this, &run, hud, ch, refreshCoop]() {
                AudioManager::instance().playSfx("ancient_blessing");
                if (run.isMultiplayer()) {
                    if (ch.effect.rfind("upgrade_card", 0) == 0) {
                        auto* ov = DeckViewerOverlay::create(
                            "选择一张牌进行升级",
                            run.localDeck(),
                            DeckViewerMode::PickToUpgrade,
                            [ch](CardInstanceId uid) {
                                GameCommand cmd;
                                cmd.type = CommandType::CompleteNeow;
                                cmd.choiceId = ch.id;
                                cmd.cardUid = uid;
                                SceneNavigator::instance().submitGameCommand(cmd);
                            });
                        addChild(ov, 35);
                    } else if (ch.effect.rfind("remove_card", 0) == 0 || ch.effect.rfind("pay_gold_remove", 0) == 0) {
                        auto* ov = DeckViewerOverlay::create(
                            "选择一张牌进行移除",
                            run.localDeck(),
                            DeckViewerMode::PickToRemove,
                            [ch](CardInstanceId uid) {
                                GameCommand cmd;
                                cmd.type = CommandType::CompleteNeow;
                                cmd.choiceId = ch.id;
                                cmd.cardUid = uid;
                                SceneNavigator::instance().submitGameCommand(cmd);
                            });
                        addChild(ov, 35);
                    } else if (ch.effect.rfind("transform_card", 0) == 0) {
                        auto* ov = DeckViewerOverlay::create(
                            "选择一张牌进行蜕变",
                            run.localDeck(),
                            DeckViewerMode::PickToTransform,
                            [ch](CardInstanceId uid) {
                                GameCommand cmd;
                                cmd.type = CommandType::CompleteNeow;
                                cmd.choiceId = ch.id;
                                cmd.cardUid = uid;
                                SceneNavigator::instance().submitGameCommand(cmd);
                            });
                        addChild(ov, 35);
                    } else {
                        GameCommand cmd;
                        cmd.type = CommandType::CompleteNeow;
                        cmd.choiceId = ch.id;
                        SceneNavigator::instance().submitGameCommand(cmd);
                    }
                    refreshCoop();
                    return;
                }

                // Handle direct Ancient relic grants cleanly if EventModel doesn't implement the custom prefix
                if (ch.effect.rfind("grant_specific_relic:", 0) == 0) {
                    const std::string rid = ch.effect.substr(21);
                    if (!rid.empty()) {
                        run.grantRelic(rid);
                        AudioManager::instance().playSfx("relic_obtain");
                    }
                    hud->refresh();
                    run.completeNeowAndOpenMap();
                    SceneNavigator::instance().gotoMap();
                    return;
                }

                const auto res = EventModel::applyChoice(run, ch);
                hud->refresh();
                if (res.needsCardSelectionForUpgrade) {
                    auto* ov = DeckViewerOverlay::create(
                        "选择一张牌进行升级",
                        run.masterDeck(),
                        DeckViewerMode::PickToUpgrade,
                        [this, &run, hud](CardInstanceId uid) {
                            const CardInstance* prev = run.findMasterDeckCard(uid);
                            CardInstance beforeCopy = prev ? *prev : CardInstance{};
                            run.upgradeCardInMasterDeck(uid);
                            const CardInstance* next = run.findMasterDeckCard(uid);
                            CardInstance afterCopy = next ? *next : beforeCopy;
                            AudioManager::instance().playSfx("card_upgrade");
                            hud->refresh();
                            if (prev) {
                                CardAnimEffects::playCardUpgradeShowcase(
                                    this,
                                    {{beforeCopy, afterCopy}},
                                    [&run]() {
                                        run.completeNeowAndOpenMap();
                                        SceneNavigator::instance().gotoMap();
                                    },
                                    SceneNavigator::instance().settings().fastMode);
                            } else {
                                run.completeNeowAndOpenMap();
                                SceneNavigator::instance().gotoMap();
                            }
                        });
                    addChild(ov, 35);
                } else if (res.needsCardSelectionForRemove) {
                    auto* ov = DeckViewerOverlay::create(
                        "选择一张牌进行移除",
                        run.masterDeck(),
                        DeckViewerMode::PickToRemove,
                        [&run](CardInstanceId uid) {
                            run.removeCardFromMasterDeck(uid);
                            run.completeNeowAndOpenMap();
                            SceneNavigator::instance().gotoMap();
                        });
                    addChild(ov, 35);
                } else if (res.needsCardSelectionForTransform) {
                    auto* ov = DeckViewerOverlay::create(
                        "选择一张牌进行蜕变",
                        run.masterDeck(),
                        DeckViewerMode::PickToTransform,
                        [&run](CardInstanceId uid) {
                            run.transformCardInMasterDeck(uid);
                            AudioManager::instance().playSfx("card_transform");
                            run.completeNeowAndOpenMap();
                            SceneNavigator::instance().gotoMap();
                        });
                    addChild(ov, 35);
                } else {
                    run.completeNeowAndOpenMap();
                    SceneNavigator::instance().gotoMap();
                }
            }, true, fontSz);
            btn->setPosition(Vec2(845.0f, y));
            if (auto* lbl = dynamic_cast<Label*>(btn->getChildByName("btn_label"))) {
                lbl->setDimensions(584.0f, btnH - 6.0f);
                lbl->setOverflow(Label::Overflow::SHRINK);
            }
            choiceContainer->addChild(btn);
            y -= step;
        }
    }

    refreshCoop();
    return true;
}

} // namespace spire
