#include "ui/CardNode.h"
#include "ui/UiTheme.h"
#include <cmath>
#include <vector>

USING_NS_CC;

namespace spire {

namespace {

bool fileExists(const std::string& path) {
    return FileUtils::getInstance()->isFileExist(path);
}

std::string resolveCardFrame(const std::string& preferred, const std::string& fallback) {
    return fileExists(preferred) ? preferred : fallback;
}

std::string enchantmentDisplayName(const std::string& id) {
    if (id.empty()) return "";
    if (id == "sharp") return "锋利";
    if (id == "nimble") return "灵巧";
    if (id == "swift") return "迅捷";
    if (id == "slither") return "滑溜";
    if (id == "momentum") return "动量";
    if (id == "vigor" || id == "vigorous") return "活力";
    if (id == "corrupted") return "腐化";
    if (id == "royal_approved") return "御准";
    if (id == "souls_power") return "魂力";
    if (id == "glam") return "魅惑";
    if (id == "teztzcataras_ember" || id == "ember") return "余烬";
    if (id == "spiral") return "螺旋";
    if (id == "sown") return "播种";
    if (id == "perfect_fit") return "契合";
    return id;
}

std::string framePathForCard(const CardDef& def) {
    if (def.cardClass == "Silent") {
        switch (def.type) {
            case CardType::Attack: return "images/cards/card_frame_silent_attack.png";
            case CardType::Skill:  return "images/cards/card_frame_silent_skill.png";
            case CardType::Power:  return "images/cards/card_frame_silent_power.png";
            default:               break;
        }
    } else if (def.cardClass == "Necrobinder") {
        switch (def.type) {
            case CardType::Attack: return "images/cards/card_frame_necro_attack.png";
            case CardType::Skill:  return "images/cards/card_frame_necro_skill.png";
            case CardType::Power:  return "images/cards/card_frame_necro_power.png";
            default:               break;
        }
    } else if (def.cardClass == "Regent") {
        switch (def.type) {
            case CardType::Attack: return "images/cards/card_frame_regent_attack.png";
            case CardType::Skill:  return "images/cards/card_frame_regent_skill.png";
            case CardType::Power:  return "images/cards/card_frame_regent_power.png";
            default:               break;
        }
    } else if (def.cardClass == "Defect") {
        switch (def.type) {
            case CardType::Attack: return resolveCardFrame("images/cards/card_frame_defect_attack.png", "images/cards/card_frame_regent_attack.png");
            case CardType::Skill:  return resolveCardFrame("images/cards/card_frame_defect_skill.png", "images/cards/card_frame_regent_skill.png");
            case CardType::Power:  return resolveCardFrame("images/cards/card_frame_defect_power.png", "images/cards/card_frame_regent_power.png");
            default:               break;
        }
    } else if (def.cardClass == "Fool") {
        switch (def.type) {
            case CardType::Attack: return resolveCardFrame("images/cards/card_frame_fool_attack.png", "images/cards/card_frame_silent_attack.png");
            case CardType::Skill:  return resolveCardFrame("images/cards/card_frame_fool_skill.png", "images/cards/card_frame_silent_skill.png");
            case CardType::Power:  return resolveCardFrame("images/cards/card_frame_fool_power.png", "images/cards/card_frame_silent_power.png");
            default:               break;
        }
    } else if (def.cardClass == "Lumine") {
        switch (def.type) {
            case CardType::Attack: return resolveCardFrame("images/cards/card_frame_lumine_attack.png", "images/cards/card_frame_regent_attack.png");
            case CardType::Skill:  return resolveCardFrame("images/cards/card_frame_lumine_skill.png", "images/cards/card_frame_regent_skill.png");
            case CardType::Power:  return resolveCardFrame("images/cards/card_frame_lumine_power.png", "images/cards/card_frame_regent_power.png");
            default:               break;
        }
    } else if (def.cardClass == "Colorless") {
        switch (def.type) {
            case CardType::Attack: return "images/cards/card_frame_colorless_attack.png";
            case CardType::Skill:  return "images/cards/card_frame_colorless_skill.png";
            case CardType::Power:  return "images/cards/card_frame_colorless_power.png";
            default:               break;
        }
    }
    switch (def.type) {
        case CardType::Attack: return "images/cards/card_frame_attack.png";
        case CardType::Skill:  return "images/cards/card_frame_skill.png";
        case CardType::Power:  return "images/cards/card_frame_power.png";
        case CardType::Status: return "images/cards/card_frame_status.png";
        case CardType::Curse:  return "images/cards/card_frame_curse.png";
        case CardType::Quest:  return resolveCardFrame("images/cards/card_frame_quest.png", "images/cards/card_frame_colorless_skill.png");
    }
    return "images/cards/card_frame_attack.png";
}

std::string rimPathForCard(const CardDef& def) {
    std::string typeKey = "skill";
    if (def.type == CardType::Attack) typeKey = "attack";
    else if (def.type == CardType::Power) typeKey = "power";

    std::string rarityKey = "common";
    if (def.rarity == CardRarity::Uncommon) rarityKey = "uncommon";
    else if (def.rarity == CardRarity::Rare) rarityKey = "rare";

    return "images/cards/rim_" + typeKey + "_" + rarityKey + ".png";
}

std::string bannerPathForRarity(CardRarity r) {
    switch (r) {
        case CardRarity::Rare:     return "images/cards/banner_rare.png";
        case CardRarity::Uncommon: return "images/cards/banner_uncommon.png";
        default:                   return "images/cards/banner_common.png";
    }
}

} // namespace

CardNode* CardNode::create(const CardInstance& card, int previewDamage, int previewBlock, bool playable, bool showUnplayableCost) {
    auto* node = new (std::nothrow) CardNode();
    if (node && node->init(card, previewDamage, previewBlock, playable, showUnplayableCost)) {
        node->autorelease();
        return node;
    }
    delete node;
    return nullptr;
}

bool CardNode::init(const CardInstance& card, int previewDamage, int previewBlock, bool playable, bool showUnplayableCost) {
    if (!Node::init()) return false;
    setContentSize(Size(kCardWidth, kCardHeight));
    setAnchorPoint(Vec2(0.5f, 0.5f));
    setCascadeOpacityEnabled(true);

    visualRoot_ = Node::create();
    visualRoot_->setContentSize(Size(kCardWidth, kCardHeight));
    visualRoot_->setAnchorPoint(Vec2(0.5f, 0.5f));
    visualRoot_->setPosition(Vec2(kCardWidth * 0.5f, kCardHeight * 0.5f));
    visualRoot_->setCascadeOpacityEnabled(true);
    addChild(visualRoot_, 0);

    glowSprite_ = UiTheme::makeSpriteOrFallback("images/cards/card_glow.png", Size(264, 354), Color4B(100, 255, 160, 180));
    glowSprite_->setPosition(Vec2(kCardWidth * 0.5f, kCardHeight * 0.5f));
    glowSprite_->setVisible(false);
    visualRoot_->addChild(glowSprite_, 0);

    // Artwork sits behind frameSprite_ so transparent Attack/Skill/Power cutouts mask cleanly
    artSprite_ = UiTheme::makeSpriteOrFallback("images/cards/art_strike.png", Size(200, 140), Color4B(35, 30, 40, 255));
    artSprite_->setPosition(Vec2(kCardWidth * 0.5f, 211.0f));
    artSprite_->setContentSize(Size(200, 140));
    visualRoot_->addChild(artSprite_, 1);

    frameSprite_ = UiTheme::makeSpriteOrFallback("images/cards/card_frame_attack.png", Size(kCardWidth, kCardHeight), Color4B(90, 32, 32, 255));
    frameSprite_->setPosition(Vec2(kCardWidth * 0.5f, kCardHeight * 0.5f));
    visualRoot_->addChild(frameSprite_, 2);

    rimSprite_ = UiTheme::makeSpriteOrFallback("images/cards/rim_attack_common.png", Size(kCardWidth, kCardHeight), Color4B(180, 180, 190, 0));
    rimSprite_->setPosition(Vec2(kCardWidth * 0.5f, kCardHeight * 0.5f));
    visualRoot_->addChild(rimSprite_, 3);

    bannerSprite_ = UiTheme::makeSpriteOrFallback("images/cards/banner_common.png", Size(240, 58), Color4B(130, 130, 140, 255));
    bannerSprite_->setPosition(Vec2(kCardWidth * 0.5f, 297.0f));
    visualRoot_->addChild(bannerSprite_, 4);

    costOrbSprite_ = UiTheme::makeSpriteOrFallback("images/cards/cost_orb.png", Size(62, 62), Color4B(210, 130, 40, 255));
    costOrbSprite_->setPosition(Vec2(26.0f, 302.0f));
    visualRoot_->addChild(costOrbSprite_, 5);

    costLabel_ = UiTheme::makeLabel("1", 26.0f, theme::kCreamText);
    costLabel_->setPosition(costOrbSprite_->getPosition());
    visualRoot_->addChild(costLabel_, 6);

    starCostBadge_ = UiTheme::makeSpriteOrFallback("images/cards/cost_star_orb.png", Size(48, 48), Color4B(40, 110, 210, 255));
    starCostBadge_->setPosition(Vec2(28.0f, 254.0f));
    starCostBadge_->setScale(0.76f);
    starCostBadge_->setVisible(false);
    visualRoot_->addChild(starCostBadge_, 5);

    starCostLabel_ = UiTheme::makeLabel("1", 20.0f, Color3B(236, 248, 255));
    starCostLabel_->setPosition(starCostBadge_->getContentSize() * 0.5f);
    starCostBadge_->addChild(starCostLabel_, 1);

    titleLabel_ = UiTheme::makeLabel("打击", 18.5f, theme::kCreamText);
    titleLabel_->setDimensions(150.0f, 28.0f);
    titleLabel_->setHorizontalAlignment(TextHAlignment::CENTER);
    titleLabel_->setVerticalAlignment(TextVAlignment::CENTER);
    titleLabel_->setOverflow(Label::Overflow::SHRINK);
    titleLabel_->setPosition(Vec2(126.0f, 299.0f));
    visualRoot_->addChild(titleLabel_, 6);

    typeLabel_ = UiTheme::makeLabel("攻击", 12.5f, theme::kCreamText);
    typeLabel_->setDimensions(120.0f, 20.0f);
    typeLabel_->setHorizontalAlignment(TextHAlignment::CENTER);
    typeLabel_->setVerticalAlignment(TextVAlignment::CENTER);
    typeLabel_->setOverflow(Label::Overflow::SHRINK);
    typeLabel_->setPosition(Vec2(kCardWidth * 0.5f, 146.0f));
    visualRoot_->addChild(typeLabel_, 6);

    descLabel_ = UiTheme::makeLabel("", 15.0f, theme::kCreamText, TextHAlignment::CENTER, 184.0f);
    descLabel_->setDimensions(184.0f, 102.0f);
    descLabel_->setHorizontalAlignment(TextHAlignment::CENTER);
    descLabel_->setVerticalAlignment(TextVAlignment::CENTER);
    descLabel_->setOverflow(Label::Overflow::SHRINK);
    descLabel_->setPosition(Vec2(kCardWidth * 0.5f, 80.0f));
    visualRoot_->addChild(descLabel_, 6);

    badgeRow_ = Node::create();
    badgeRow_->setPosition(Vec2(kCardWidth * 0.5f, 266.0f));
    visualRoot_->addChild(badgeRow_, 7);

    enchantBadge_ = Node::create();
    enchantBadge_->setPosition(Vec2(kCardWidth * 0.5f, 18.0f));
    enchantBadge_->setVisible(false);
    visualRoot_->addChild(enchantBadge_, 7);

    refresh(card, previewDamage, previewBlock, playable, showUnplayableCost);
    return true;
}

void CardNode::refresh(const CardInstance& card, int previewDamage, int previewBlock, bool playable, bool showUnplayableCost, int overrideCost) {
    cardUid_ = card.uid;
    defId_ = card.defId;
    playable_ = playable;
    unplayableTint_ = showUnplayableCost && !playable;

    const auto* def = card.def();
    if (!def) return;
    targetType_ = def->target;

    if (auto* tex = Director::getInstance()->getTextureCache()->addImage(framePathForCard(*def))) {
        frameSprite_->setTexture(tex);
    }
    if (rimSprite_) {
        if (auto* tex = Director::getInstance()->getTextureCache()->addImage(rimPathForCard(*def))) {
            rimSprite_->setTexture(tex);
        }
    }
    if (auto* tex = Director::getInstance()->getTextureCache()->addImage(bannerPathForRarity(def->rarity))) {
        bannerSprite_->setTexture(tex);
    }
    const std::string artPath = "images/cards/" + (def->art.empty() ? std::string("art_strike") : def->art) + ".png";
    if (fileExists(artPath)) {
        if (auto* tex = Director::getInstance()->getTextureCache()->addImage(artPath)) {
            artSprite_->setTexture(tex);
        }
    } else if (fileExists("images/cards/art_strike.png")) {
        if (auto* tex = Director::getInstance()->getTextureCache()->addImage("images/cards/art_strike.png")) {
            artSprite_->setTexture(tex);
        }
    }

    std::string normalOrb = "images/cards/cost_orb.png";
    if (def->cardClass == "Silent") normalOrb = "images/cards/cost_orb_silent.png";
    else if (def->cardClass == "Necrobinder") normalOrb = "images/cards/cost_orb_necro.png";
    else if (def->cardClass == "Regent") normalOrb = "images/cards/cost_orb_regent.png";
    else if (def->cardClass == "Defect") normalOrb = resolveCardFrame("images/cards/cost_orb_defect.png", "images/cards/cost_orb_regent.png");
    else if (def->cardClass == "Fool") normalOrb = resolveCardFrame("images/cards/cost_orb_fool.png", "images/cards/cost_orb_silent.png");
    else if (def->cardClass == "Lumine") normalOrb = resolveCardFrame("images/cards/cost_orb_lumine.png", "images/cards/cost_orb_regent.png");
    else if (def->cardClass == "Colorless") normalOrb = "images/cards/cost_orb_colorless.png";
    const std::string orbPath = unplayableTint_ ? "images/cards/cost_orb_unplayable.png" : normalOrb;
    if (fileExists(orbPath)) {
        if (auto* orbTex = Director::getInstance()->getTextureCache()->addImage(orbPath)) {
            costOrbSprite_->setTexture(orbTex);
        }
    }

    const int displayCost = (overrideCost >= 0) ? overrideCost : card.cost();
    if (unplayableTint_) {
        frameSprite_->setColor(Color3B(188, 184, 196));
        artSprite_->setColor(Color3B(188, 184, 196));
        if (rimSprite_) rimSprite_->setColor(Color3B(188, 184, 196));
        bannerSprite_->setColor(Color3B(196, 192, 204));
        costOrbSprite_->setVisible(true);
        costLabel_->setVisible(true);
        if (card.isXCost()) {
            costLabel_->setString("X");
        } else if (!card.isPlayableType()) {
            costLabel_->setString("×");
        } else {
            costLabel_->setString(std::to_string(displayCost));
        }
        costLabel_->setColor(Color3B(255, 68, 68));
    } else {
        frameSprite_->setColor(Color3B::WHITE);
        artSprite_->setColor(Color3B::WHITE);
        if (rimSprite_) rimSprite_->setColor(Color3B::WHITE);
        bannerSprite_->setColor(Color3B::WHITE);
        if (card.isXCost()) {
            costLabel_->setString("X");
            costLabel_->setColor(theme::kCreamText);
            costOrbSprite_->setVisible(true);
            costLabel_->setVisible(true);
        } else if (!card.isPlayableType()) {
            costOrbSprite_->setVisible(false);
            costLabel_->setVisible(false);
        } else {
            costOrbSprite_->setVisible(true);
            costLabel_->setVisible(true);
            costLabel_->setString(std::to_string(displayCost));
            costLabel_->setColor(displayCost < (card.upgraded ? def->upgradedCost : def->cost) ? theme::kGreenText : theme::kCreamText);
        }
    }

    if (starCostBadge_ && starCostLabel_) {
        const int sCost = card.starCost();
        starCostBadge_->setVisible(sCost > 0);
        if (sCost > 0) {
            starCostLabel_->setString(std::to_string(sCost));
            starCostLabel_->setColor(unplayableTint_ ? Color3B(255, 92, 92) : Color3B(236, 248, 255));
        }
    }

    titleLabel_->setString(card.displayName());
    titleLabel_->setColor(card.upgraded ? theme::kGreenText : theme::kCreamText);
    typeLabel_->setString(cardTypeNameCn(def->type));

    descLabel_->setString(card.formatDescription(previewDamage, previewBlock));
    const int baseD = card.baseDamage();
    const int baseB = card.baseBlock();
    if ((previewDamage > baseD && baseD > 0) || (previewBlock > baseB && baseB > 0)) {
        descLabel_->setColor(theme::kGreenText);
    } else if ((previewDamage >= 0 && previewDamage < baseD) || (previewBlock >= 0 && previewBlock < baseB)) {
        descLabel_->setColor(theme::kRedText);
    } else {
        descLabel_->setColor(theme::kCreamText);
    }

    setPlayableGlow(playable_);

    // Rebuild STS2 keyword badges cleanly along top of art window (never overlapping cost orbs or text)
    if (badgeRow_) {
        badgeRow_->removeAllChildren();
        struct BadgeSpec {
            std::string text;
            Color4F bg;
            Color4F border;
            Color3B fg;
        };
        std::vector<BadgeSpec> badges;
        if (def->element != ElementType::None) {
            Color4F bg(0.2f, 0.2f, 0.28f, 0.92f), bd(0.8f, 0.8f, 0.9f, 0.95f);
            Color3B fg = Color3B::WHITE;
            switch (def->element) {
                case ElementType::Pyro:    bg = Color4F(0.45f, 0.12f, 0.08f, 0.94f); bd = Color4F(1.0f, 0.45f, 0.25f, 0.98f); fg = Color3B(255, 200, 175); break;
                case ElementType::Hydro:   bg = Color4F(0.06f, 0.24f, 0.46f, 0.94f); bd = Color4F(0.28f, 0.78f, 1.0f, 0.98f); fg = Color3B(188, 238, 255); break;
                case ElementType::Cryo:    bg = Color4F(0.10f, 0.30f, 0.40f, 0.94f); bd = Color4F(0.62f, 0.94f, 1.0f, 0.98f); fg = Color3B(218, 248, 255); break;
                case ElementType::Electro: bg = Color4F(0.28f, 0.10f, 0.44f, 0.94f); bd = Color4F(0.78f, 0.45f, 1.0f, 0.98f); fg = Color3B(234, 198, 255); break;
                case ElementType::Dendro:  bg = Color4F(0.08f, 0.32f, 0.14f, 0.94f); bd = Color4F(0.50f, 0.94f, 0.38f, 0.98f); fg = Color3B(204, 255, 184); break;
                case ElementType::Anemo:   bg = Color4F(0.06f, 0.32f, 0.28f, 0.94f); bd = Color4F(0.42f, 0.96f, 0.80f, 0.98f); fg = Color3B(194, 255, 238); break;
                case ElementType::Geo:     bg = Color4F(0.36f, 0.26f, 0.08f, 0.94f); bd = Color4F(0.98f, 0.80f, 0.28f, 0.98f); fg = Color3B(255, 236, 168); break;
                default: break;
            }
            badges.push_back({elementNameCn(def->element), bg, bd, fg});
        }
        if (card.isSly()) {
            badges.push_back({"狡诈", Color4F(0.24f, 0.08f, 0.34f, 0.92f), Color4F(0.84f, 0.46f, 1.0f, 0.95f), Color3B(238, 198, 255)});
        }
        const int replayVal = card.totalReplay();
        if (replayVal > 0) {
            badges.push_back({"重放x" + std::to_string(replayVal), Color4F(0.08f, 0.22f, 0.34f, 0.92f), Color4F(0.36f, 0.82f, 1.0f, 0.95f), Color3B(188, 238, 255)});
        }
        if (card.isEternal()) {
            badges.push_back({"永恒", Color4F(0.26f, 0.20f, 0.06f, 0.92f), Color4F(0.98f, 0.80f, 0.28f, 0.95f), Color3B(255, 236, 168)});
        }
        if (card.isShoot()) {
            badges.push_back({"射击", Color4F(0.32f, 0.14f, 0.06f, 0.92f), Color4F(1.0f, 0.56f, 0.24f, 0.95f), Color3B(255, 212, 160)});
        } else if (card.isDislodge()) {
            badges.push_back({"拔矢", Color4F(0.30f, 0.10f, 0.12f, 0.92f), Color4F(0.96f, 0.42f, 0.42f, 0.95f), Color3B(255, 196, 196)});
        }

        if (!badges.empty()) {
            constexpr float kBadgeH = 18.0f;
            constexpr float kGap = 4.0f;
            std::vector<float> widths;
            float totalW = 0.0f;
            for (const auto& b : badges) {
                const float w = (b.text.size() > 6) ? 46.0f : 36.0f;
                widths.push_back(w);
                totalW += w;
            }
            totalW += kGap * static_cast<float>(badges.size() - 1);
            // Offset slightly right when star cost badge is shown on top-left
            const float centerX = (card.starCost() > 0) ? 18.0f : 0.0f;
            // Right-anchor inside card art area so left cost orb (x <= 52 -> local <= -68) is never covered
            const float rightEdge = 96.0f;
            float x = std::min(centerX - totalW * 0.5f, rightEdge - totalW);
            x = std::max(x, (card.starCost() > 0) ? -68.0f : -84.0f);

            for (std::size_t i = 0; i < badges.size(); ++i) {
                const float w = widths[i];
                const auto& b = badges[i];
                auto* pill = DrawNode::create();
                pill->drawSolidRect(Vec2(x, -kBadgeH * 0.5f), Vec2(x + w, kBadgeH * 0.5f), b.bg);
                pill->drawRect(Vec2(x, -kBadgeH * 0.5f), Vec2(x + w, kBadgeH * 0.5f), b.border);
                badgeRow_->addChild(pill, 0);

                auto* lbl = UiTheme::makeLabel(b.text, 10.5f, b.fg);
                lbl->setDimensions(w - 2.0f, kBadgeH);
                lbl->setHorizontalAlignment(TextHAlignment::CENTER);
                lbl->setVerticalAlignment(TextVAlignment::CENTER);
                lbl->setOverflow(Label::Overflow::SHRINK);
                lbl->setPosition(Vec2(x + w * 0.5f, 0.0f));
                badgeRow_->addChild(lbl, 1);

                x += w + kGap;
            }
        }
    }

    // Enchantment ribbon along bottom card margin (never overlapping description text)
    if (enchantBadge_) {
        enchantBadge_->removeAllChildren();
        const std::string ench = !card.enchantmentId.empty() ? card.enchantmentId : def->enchantmentDefault;
        if (!ench.empty()) {
            enchantBadge_->setVisible(true);
            const std::string label = "✦ 附魔: " + enchantmentDisplayName(ench);
            constexpr float ew = 166.0f;
            constexpr float eh = 18.0f;
            auto* bg = DrawNode::create();
            bg->drawSolidRect(Vec2(-ew * 0.5f, -eh * 0.5f), Vec2(ew * 0.5f, eh * 0.5f), Color4F(0.20f, 0.08f, 0.30f, 0.94f));
            bg->drawRect(Vec2(-ew * 0.5f, -eh * 0.5f), Vec2(ew * 0.5f, eh * 0.5f), Color4F(0.92f, 0.68f, 1.0f, 0.95f));
            enchantBadge_->addChild(bg, 0);

            auto* lbl = UiTheme::makeLabel(label, 11.0f, Color3B(240, 208, 255));
            lbl->setDimensions(ew - 8.0f, eh);
            lbl->setHorizontalAlignment(TextHAlignment::CENTER);
            lbl->setVerticalAlignment(TextVAlignment::CENTER);
            lbl->setOverflow(Label::Overflow::SHRINK);
            enchantBadge_->addChild(lbl, 1);
        } else {
            enchantBadge_->setVisible(false);
        }
    }
}

void CardNode::setPlayableGlow(bool playable) {
    playable_ = playable;
    glowSprite_->setVisible(playable);
    glowSprite_->setColor(Color3B(100, 240, 255));
}

void CardNode::setHighlighted(bool highlighted) {
    setHoveredState(highlighted);
}

void CardNode::setHoveredState(bool hovered) {
    if (hovered) {
        glowSprite_->setVisible(true);
        glowSprite_->setColor(unplayableTint_ ? Color3B(235, 68, 68) : Color3B(255, 222, 84));
    } else if (playable_) {
        glowSprite_->setVisible(true);
        glowSprite_->setColor(Color3B(100, 240, 255));
    } else {
        glowSprite_->setVisible(false);
    }
}

void CardNode::playSelectPulse() {
    if (!visualRoot_) return;
    visualRoot_->stopActionByTag(9102);
    visualRoot_->setScale(1.0f);
    auto* seq = Sequence::create(
        ScaleTo::create(0.06f, 1.09f),
        EaseBackOut::create(ScaleTo::create(0.11f, 1.0f)),
        nullptr);
    seq->setTag(9102);
    visualRoot_->runAction(seq);
}

void CardNode::playRejectAnimation() {
    if (!visualRoot_) return;
    const Vec2 home(kCardWidth * 0.5f, kCardHeight * 0.5f);
    visualRoot_->stopActionByTag(9101);
    visualRoot_->setPosition(home);
    auto* shake = Sequence::create(
        MoveTo::create(0.035f, home + Vec2(-11.0f, 0.0f)),
        MoveTo::create(0.045f, home + Vec2(11.0f, 0.0f)),
        MoveTo::create(0.045f, home + Vec2(-7.0f, 0.0f)),
        MoveTo::create(0.045f, home + Vec2(7.0f, 0.0f)),
        MoveTo::create(0.035f, home + Vec2(-3.0f, 0.0f)),
        MoveTo::create(0.035f, home),
        nullptr);
    shake->setTag(9101);
    visualRoot_->runAction(shake);

    if (costOrbSprite_) {
        costOrbSprite_->stopAllActions();
        costOrbSprite_->setScale(1.0f);
        costOrbSprite_->runAction(Sequence::create(
            ScaleTo::create(0.06f, 1.38f),
            EaseBackOut::create(ScaleTo::create(0.16f, 1.0f)),
            nullptr));
    }
    if (costLabel_) {
        costLabel_->stopAllActions();
        costLabel_->setScale(1.0f);
        costLabel_->runAction(Sequence::create(
            ScaleTo::create(0.06f, 1.38f),
            EaseBackOut::create(ScaleTo::create(0.16f, 1.0f)),
            nullptr));
    }
    if (glowSprite_) {
        glowSprite_->setVisible(true);
        glowSprite_->setColor(Color3B(255, 58, 58));
    }
}

void CardNode::playUpgradeEffect(float delay) {
    if (!visualRoot_) return;
    visualRoot_->stopActionByTag(9105);
    visualRoot_->setScale(1.0f);

    auto* seq = Sequence::create(
        DelayTime::create(std::max(0.0f, delay)),
        ScaleTo::create(0.07f, 0.08f, 1.15f),
        CallFunc::create([this]() {
            if (glowSprite_) {
                glowSprite_->stopActionByTag(9106);
                glowSprite_->setVisible(true);
                glowSprite_->setColor(Color3B(255, 224, 92));
                auto* glowSeq = Sequence::create(
                    ScaleTo::create(0.12f, 1.14f),
                    ScaleTo::create(0.22f, 1.0f),
                    CallFunc::create([this]() {
                        if (glowSprite_) {
                            glowSprite_->setVisible(playable_);
                            glowSprite_->setColor(Color3B(100, 240, 255));
                        }
                    }),
                    nullptr);
                glowSeq->setTag(9106);
                glowSprite_->runAction(glowSeq);
            }

            const Vec2 center(kCardWidth * 0.5f, kCardHeight * 0.5f);
            auto* ring = DrawNode::create();
            ring->drawCircle(Vec2::ZERO, 88.0f, 0.0f, 32, false, Color4F(1.0f, 0.88f, 0.30f, 0.96f));
            ring->setPosition(center);
            ring->setScale(0.30f);
            visualRoot_->addChild(ring, 12);
            ring->runAction(Sequence::create(
                EaseExponentialOut::create(ScaleTo::create(0.28f, 1.85f)),
                ScaleTo::create(0.08f, 1.95f, 0.02f),
                RemoveSelf::create(),
                nullptr));

            constexpr float kTwoPi = 6.2831853f;
            for (int i = 0; i < 10; ++i) {
                const float angle = kTwoPi * static_cast<float>(i) / 10.0f;
                const Vec2 d(std::cos(angle) * 125.0f, std::sin(angle) * 125.0f);
                auto* sp = DrawNode::create();
                Vec2 pts[4] = {Vec2(0.0f, 7.0f), Vec2(4.2f, 0.0f), Vec2(0.0f, -7.0f), Vec2(-4.2f, 0.0f)};
                sp->drawSolidPoly(pts, 4, (i % 2 == 0) ? Color4F(1.0f, 0.88f, 0.28f, 1.0f) : Color4F(0.45f, 0.96f, 0.54f, 1.0f));
                sp->setPosition(center);
                visualRoot_->addChild(sp, 13);
                sp->runAction(Sequence::create(
                    Spawn::create(
                        EaseExponentialOut::create(MoveBy::create(0.36f, d)),
                        ScaleTo::create(0.36f, 0.02f),
                        nullptr),
                    RemoveSelf::create(),
                    nullptr));
            }

            auto* lbl = UiTheme::makeLabel("+升级", 22.0f, theme::kGreenText);
            lbl->setPosition(center + Vec2(0.0f, 118.0f));
            visualRoot_->addChild(lbl, 14);
            lbl->runAction(Sequence::create(
                Spawn::create(
                    MoveBy::create(0.55f, Vec2(0.0f, 38.0f)),
                    Sequence::create(DelayTime::create(0.25f), FadeOut::create(0.30f), nullptr),
                    nullptr),
                RemoveSelf::create(),
                nullptr));
        }),
        EaseBackOut::create(ScaleTo::create(0.16f, 1.0f, 1.0f)),
        nullptr);
    seq->setTag(9105);
    visualRoot_->runAction(seq);
}

bool CardNode::hitTestWorld(const Vec2& worldPos) const {
    const Vec2 local = convertToNodeSpace(worldPos);
    return Rect(0.0f, 0.0f, kCardWidth, kCardHeight).containsPoint(local);
}

} // namespace spire
