#include "scenes/ShopScene.h"
#include "core/model/ContentDatabase.h"
#include "core/model/ShopModel.h"
#include "scenes/SceneNavigator.h"
#include "ui/CardNode.h"
#include "ui/DeckViewerOverlay.h"
#include "ui/TopHudBar.h"
#include "ui/UiTheme.h"

USING_NS_CC;

namespace spire {

Scene* ShopScene::createScene() {
    return ShopScene::create();
}

bool ShopScene::init() {
    if (!Scene::init()) return false;

    auto& run = SceneNavigator::instance().run();

    auto* bg = UiTheme::makeSpriteOrFallback("images/bg/bg_shop.png", Size(1280, 720), Color4B(24, 18, 32, 255));
    bg->setPosition(Vec2(640.0f, 360.0f));
    addChild(bg, 0);

    auto* rug = UiTheme::makeSpriteOrFallback("images/ui/shop_rug.png", Size(980, 520), Color4B(92, 26, 36, 240));
    rug->setPosition(Vec2(640.0f, 350.0f));
    addChild(rug, 1);

    hudBar_ = TopHudBar::create(run);
    hudBar_->setOnDeckClicked([this, &run]() {
        addChild(DeckViewerOverlay::create("当前牌组", run.localDeck()), 30);
    });
    addChild(hudBar_, 20);

    msgLabel_ = UiTheme::makeLabel("“欢迎光临，看看这些好货吧……”", 20.0f, theme::kGoldText);
    msgLabel_->setPosition(Vec2(640.0f, 622.0f));
    addChild(msgLabel_, 4);

    shelfLayer_ = Node::create();
    addChild(shelfLayer_, 5);

    auto* leaveBtn = UiTheme::makeButton(run.isMultiplayer() ? "准备离开" : "离开商店", Size(240.0f, 46.0f), [&run]() {
        if (run.isMultiplayer()) {
            const bool cur = run.isPlayerRoomReady(run.localPlayerId());
            GameCommand cmd;
            cmd.type = CommandType::RoomReady;
            cmd.readyFlag = !cur;
            SceneNavigator::instance().submitGameCommand(cmd);
        } else {
            run.completeNonCombatRoomAndOpenMap();
            SceneNavigator::instance().gotoMap();
        }
    }, false, 17.5f);
    leaveBtn->setPosition(Vec2(1110.0f, 60.0f));
    addChild(leaveBtn, 6);

    Label* coopStatusLbl = nullptr;
    if (run.isMultiplayer()) {
        coopStatusLbl = UiTheme::makeLabel("", 14.0f, theme::kCreamText, TextHAlignment::LEFT, 760.0f);
        coopStatusLbl->setAnchorPoint(Vec2(0.0f, 0.5f));
        coopStatusLbl->setPosition(Vec2(180.0f, 60.0f));
        addChild(coopStatusLbl, 6);

        auto updateLeaveAndRoster = [&run, leaveBtn, coopStatusLbl]() {
            const bool meReady = run.isPlayerRoomReady(run.localPlayerId());
            const std::string prog = std::to_string(run.roomReadyCount()) + "/" + std::to_string(run.requiredRoomReadyCount());
            if (auto* lbl = dynamic_cast<Label*>(leaveBtn->getChildByName("btn_label"))) {
                lbl->setString(meReady ? ("等待队友 (" + prog + ") · 取消") : ("准备离开 (" + prog + ")"));
            }
            if (coopStatusLbl) {
                std::string txt = "独立商店 · ";
                for (const Player* p : run.partyPlayers()) {
                    if (!p) continue;
                    txt += p->name() + (run.isPlayerRoomReady(p->uid) ? "[已准备] " : "[逛店] ");
                }
                coopStatusLbl->setString(txt);
            }
        };
        updateLeaveAndRoster();

        SceneNavigator::instance().setOnCoopStateUpdated([this, updateLeaveAndRoster]() {
            rebuildShelf();
            updateLeaveAndRoster();
        });
        auto lastVer = std::make_shared<std::uint64_t>(run.stateVersion());
        auto lastNotice = std::make_shared<std::uint64_t>(SceneNavigator::instance().coopNoticeSeq());
        auto exitTriggered = std::make_shared<bool>(false);
        schedule([this, &run, updateLeaveAndRoster, lastVer, lastNotice, exitTriggered](float) {
            if (!run.isMultiplayer() || *exitTriggered || SceneNavigator::instance().isSceneTransitioning()) return;
            if (run.phase() != RunPhase::ShopScreen) {
                *exitTriggered = true;
                unschedule("shop_coop_dirty_sync");
                SceneNavigator::instance().enterCurrentRoom();
                return;
            }
            const std::uint64_t nseq = SceneNavigator::instance().coopNoticeSeq();
            if (nseq != *lastNotice) {
                *lastNotice = nseq;
                if (msgLabel_ && !SceneNavigator::instance().coopNoticeText().empty()) {
                    msgLabel_->setString(SceneNavigator::instance().coopNoticeText());
                    msgLabel_->setColor(theme::kRedText);
                }
            }
            if (run.stateVersion() != *lastVer) {
                *lastVer = run.stateVersion();
                rebuildShelf();
                updateLeaveAndRoster();
            }
        }, "shop_coop_dirty_sync");
    }

    rebuildShelf();
    return true;
}

void ShopScene::rebuildShelf() {
    shelfLayer_->removeAllChildren();
    auto& run = SceneNavigator::instance().run();
    auto& shop = run.localShop();
    hudBar_->refresh();

    // 7 Cards across top shelf
    const float cardScale = 0.50f;
    for (int i = 0; i < static_cast<int>(shop.cards.size()); ++i) {
        const auto& sc = shop.cards[static_cast<std::size_t>(i)];
        const float x = 230.0f + i * 136.0f;
        const float y = 472.0f;
        if (sc.sold) {
            auto* soldLbl = UiTheme::makeLabel("已售", 18.0f, theme::kMutedText);
            soldLbl->setPosition(Vec2(x, y));
            shelfLayer_->addChild(soldLbl);
            continue;
        }
        auto* cn = CardNode::create(sc.card, -1, -1, run.localPlayer().gold >= sc.price);
        cn->setScale(cardScale);
        cn->setPosition(Vec2(x, y));
        shelfLayer_->addChild(cn, 1);

        if (sc.onSale) {
            auto* sale = UiTheme::makeSpriteOrFallback("images/ui/sale_tag.png", Size(76, 30), Color4B::RED);
            sale->setPosition(Vec2(x + 28.0f, y + 66.0f));
            shelfLayer_->addChild(sale, 3);
            auto* sLbl = UiTheme::makeLabel("5折!", 13.0f, Color3B::WHITE);
            sLbl->setPosition(sale->getPosition());
            shelfLayer_->addChild(sLbl, 4);
        }

        auto* priceLbl = UiTheme::makeLabel(std::to_string(sc.price) + " G", 17.0f,
                                            run.localPlayer().gold >= sc.price ? theme::kGoldText : theme::kRedText);
        priceLbl->setPosition(Vec2(x, y - 98.0f));
        shelfLayer_->addChild(priceLbl, 2);

        auto* btn = ui::Button::create();
        btn->setScale9Enabled(true);
        btn->setContentSize(Size(CardNode::kCardWidth * cardScale, CardNode::kCardHeight * cardScale));
        btn->setPosition(Vec2(x, y));
        btn->addClickEventListener([this, &run, &shop, i](Ref*) {
            if (run.isMultiplayer()) {
                GameCommand cmd;
                cmd.type = CommandType::ShopAction;
                cmd.choiceId = "buy_card";
                cmd.slotIndex = i;
                SceneNavigator::instance().submitGameCommand(cmd);
            } else if (ShopModel::buyCard(run, shop, i)) {
                msgLabel_->setString("购买成功！卡牌已加入牌组。");
                SceneNavigator::instance().saveRun();
                rebuildShelf();
            } else {
                msgLabel_->setString("金币不足！");
            }
        });
        shelfLayer_->addChild(btn, 5);
    }

    // 3 Relics bottom-left
    for (int i = 0; i < static_cast<int>(shop.relics.size()); ++i) {
        const auto& sr = shop.relics[static_cast<std::size_t>(i)];
        const float x = 250.0f + i * 135.0f;
        const float y = 232.0f;
        if (sr.sold) continue;
        const auto* rdef = ContentDatabase::instance().findRelic(sr.relicId);
        const std::string icon = rdef ? ("images/relics/" + rdef->icon + ".png") : "images/relics/relic_vajra.png";

        auto* btn = ui::Button::create(icon, icon);
        btn->setPosition(Vec2(x, y));
        btn->setScale(1.05f);
        btn->addClickEventListener([this, &run, &shop, i, rdef](Ref*) {
            if (run.isMultiplayer()) {
                GameCommand cmd;
                cmd.type = CommandType::ShopAction;
                cmd.choiceId = "buy_relic";
                cmd.slotIndex = i;
                SceneNavigator::instance().submitGameCommand(cmd);
            } else if (ShopModel::buyRelic(run, shop, i)) {
                msgLabel_->setString(std::string("购得遗物：") + (rdef ? rdef->name : ""));
                SceneNavigator::instance().saveRun();
                rebuildShelf();
            } else {
                msgLabel_->setString("金币不足！");
            }
        });
        shelfLayer_->addChild(btn, 2);

        auto* nameLbl = UiTheme::makeLabel(rdef ? rdef->name : sr.relicId, 14.0f, theme::kCreamText);
        nameLbl->setDimensions(116.0f, 24.0f);
        nameLbl->setHorizontalAlignment(TextHAlignment::CENTER);
        nameLbl->setVerticalAlignment(TextVAlignment::CENTER);
        nameLbl->setOverflow(Label::Overflow::SHRINK);
        nameLbl->setPosition(Vec2(x, y - 42.0f));
        shelfLayer_->addChild(nameLbl, 2);

        auto* pLbl = UiTheme::makeLabel(std::to_string(sr.price) + " G", 16.0f,
                                        run.localPlayer().gold >= sr.price ? theme::kGoldText : theme::kRedText);
        pLbl->setPosition(Vec2(x, y - 64.0f));
        shelfLayer_->addChild(pLbl, 2);
    }

    // 3 Potions bottom-center
    for (int i = 0; i < static_cast<int>(shop.potions.size()); ++i) {
        const auto& sp = shop.potions[static_cast<std::size_t>(i)];
        const float x = 670.0f + i * 110.0f;
        const float y = 232.0f;
        if (sp.sold) continue;
        const auto* pdef = ContentDatabase::instance().findPotion(sp.potionId);
        const std::string icon = pdef ? ("images/potions/" + pdef->icon + ".png") : "images/potions/potion_fire.png";

        auto* btn = ui::Button::create(icon, icon);
        btn->setPosition(Vec2(x, y));
        btn->setScale(0.95f);
        btn->addClickEventListener([this, &run, &shop, i, pdef](Ref*) {
            if (run.isMultiplayer()) {
                GameCommand cmd;
                cmd.type = CommandType::ShopAction;
                cmd.choiceId = "buy_potion";
                cmd.slotIndex = i;
                SceneNavigator::instance().submitGameCommand(cmd);
            } else if (ShopModel::buyPotion(run, shop, i)) {
                msgLabel_->setString(std::string("购得药水：") + (pdef ? pdef->name : ""));
                SceneNavigator::instance().saveRun();
                rebuildShelf();
            } else {
                msgLabel_->setString("金币不足或药水栏已满！");
            }
        });
        shelfLayer_->addChild(btn, 2);

        auto* nLbl = UiTheme::makeLabel(pdef ? pdef->name : sp.potionId, 14.0f, theme::kCreamText);
        nLbl->setDimensions(102.0f, 24.0f);
        nLbl->setHorizontalAlignment(TextHAlignment::CENTER);
        nLbl->setVerticalAlignment(TextVAlignment::CENTER);
        nLbl->setOverflow(Label::Overflow::SHRINK);
        nLbl->setPosition(Vec2(x, y - 42.0f));
        shelfLayer_->addChild(nLbl, 2);

        auto* pLbl = UiTheme::makeLabel(std::to_string(sp.price) + " G", 16.0f,
                                        run.localPlayer().gold >= sp.price ? theme::kGoldText : theme::kRedText);
        pLbl->setPosition(Vec2(x, y - 64.0f));
        shelfLayer_->addChild(pLbl, 2);
    }

    // Card Removal Service bottom-right
    const int remCost = ShopModel::currentRemovalCostForPlayer(run, run.localPlayerId());
    const std::string remText = shop.removalUsedThisShop
                                    ? "本次已删牌"
                                    : ("删牌服务\n" + std::to_string(remCost) + " G");
    auto* remBtn = UiTheme::makeButton(remText, Size(160.0f, 78.0f), [this, &run, &shop, remCost]() {
        if (shop.removalUsedThisShop) return;
        if (run.localPlayer().gold < remCost) {
            msgLabel_->setString("金币不足以删除卡牌！");
            return;
        }
        auto* ov = DeckViewerOverlay::create(
            "选择要从牌组永久移除的卡牌",
            run.localDeck(),
            DeckViewerMode::PickToRemove,
            [this, &run, &shop](CardInstanceId uid) {
                if (run.isMultiplayer()) {
                    GameCommand cmd;
                    cmd.type = CommandType::ShopAction;
                    cmd.choiceId = "remove_card";
                    cmd.cardUid = uid;
                    SceneNavigator::instance().submitGameCommand(cmd);
                } else if (ShopModel::removeCard(run, shop, uid)) {
                    msgLabel_->setString("已永久移除选定卡牌！");
                    SceneNavigator::instance().saveRun();
                    rebuildShelf();
                }
            });
        ov->setName("modal_overlay");
        addChild(ov, 35);
    }, !shop.removalUsedThisShop, 17.0f);
    remBtn->setPosition(Vec2(1015.0f, 224.0f));
    remBtn->setEnabled(!shop.removalUsedThisShop);
    shelfLayer_->addChild(remBtn, 4);
}

} // namespace spire
