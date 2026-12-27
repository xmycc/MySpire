#pragma once

#include "core/generic/StrongId.h"
#include <cstdint>
#include <string>

namespace spire {

struct CardTag {};
struct MonsterTag {};
struct RelicTag {};
struct MapNodeTag {};
struct PlayerTag {};

using CardInstanceId = StrongId<CardTag, std::uint32_t>;
using MonsterInstanceId = StrongId<MonsterTag, std::uint32_t>;
using RelicInstanceId = StrongId<RelicTag, std::uint32_t>;
using MapNodeId = StrongId<MapNodeTag, std::uint32_t>;
using PlayerId = StrongId<PlayerTag, std::uint32_t>;

enum class CharacterClass {
    Ironclad = 0,
    Silent,
    Necrobinder,
    Regent,
    Defect,
    Fool,
    Lumine
};

inline const char* characterNameCn(CharacterClass c) noexcept {
    switch (c) {
        case CharacterClass::Ironclad:    return "铁甲战士";
        case CharacterClass::Silent:      return "静默猎手";
        case CharacterClass::Necrobinder: return "亡灵契约师";
        case CharacterClass::Regent:      return "储君";
        case CharacterClass::Defect:      return "故障机器人";
        case CharacterClass::Fool:        return "弄臣";
        case CharacterClass::Lumine:      return "荧";
    }
    return "铁甲战士";
}

inline const char* characterClassKey(CharacterClass c) noexcept {
    switch (c) {
        case CharacterClass::Ironclad:    return "Ironclad";
        case CharacterClass::Silent:      return "Silent";
        case CharacterClass::Necrobinder: return "Necrobinder";
        case CharacterClass::Regent:      return "Regent";
        case CharacterClass::Defect:      return "Defect";
        case CharacterClass::Fool:        return "Fool";
        case CharacterClass::Lumine:      return "Lumine";
    }
    return "Ironclad";
}

inline const char* characterSpriteKey(CharacterClass c) noexcept {
    switch (c) {
        case CharacterClass::Ironclad:    return "hero_ironclad";
        case CharacterClass::Silent:      return "hero_silent";
        case CharacterClass::Necrobinder: return "hero_necrobinder";
        case CharacterClass::Regent:      return "hero_regent";
        case CharacterClass::Defect:      return "hero_defect";
        case CharacterClass::Fool:        return "hero_fool";
        case CharacterClass::Lumine:      return "hero_lumine";
    }
    return "hero_ironclad";
}

inline int characterMaxHp(CharacterClass c) noexcept {
    switch (c) {
        case CharacterClass::Ironclad:    return 80;
        case CharacterClass::Silent:      return 70;
        case CharacterClass::Necrobinder: return 66;
        case CharacterClass::Regent:      return 75;
        case CharacterClass::Defect:      return 75;
        case CharacterClass::Fool:        return 77;
        case CharacterClass::Lumine:      return 74;
    }
    return 80;
}

inline int characterAscMaxHp(CharacterClass c) noexcept {
    switch (c) {
        case CharacterClass::Ironclad:    return 64;
        case CharacterClass::Silent:      return 56;
        case CharacterClass::Necrobinder: return 52;
        case CharacterClass::Regent:      return 60;
        case CharacterClass::Defect:      return 60;
        case CharacterClass::Fool:        return 61;
        case CharacterClass::Lumine:      return 59;
    }
    return 64;
}

inline const char* characterStarterRelic(CharacterClass c) noexcept {
    switch (c) {
        case CharacterClass::Ironclad:    return "burning_blood";
        case CharacterClass::Silent:      return "ring_of_the_snake";
        case CharacterClass::Necrobinder: return "bound_phylactery";
        case CharacterClass::Regent:      return "divine_right";
        case CharacterClass::Defect:      return "cracked_core";
        case CharacterClass::Fool:        return "song_bow";
        case CharacterClass::Lumine:      return "statue_resonance";
    }
    return "burning_blood";
}

enum class ActId {
    Overgrowth = 0,
    Underdocks,
    Hive,
    Glory
};

inline const char* actIdKey(ActId a) noexcept {
    switch (a) {
        case ActId::Overgrowth: return "overgrowth";
        case ActId::Underdocks: return "underdocks";
        case ActId::Hive:       return "hive";
        case ActId::Glory:      return "glory";
    }
    return "overgrowth";
}

inline const char* actIdNameCn(ActId a) noexcept {
    switch (a) {
        case ActId::Overgrowth: return "第一幕 · 密林";
        case ActId::Underdocks: return "第一幕 · 暗港";
        case ActId::Hive:       return "第二幕 · 巢穴";
        case ActId::Glory:      return "第三幕 · 荣耀";
    }
    return "第一幕 · 密林";
}

inline int actNumberForActId(ActId a) noexcept {
    switch (a) {
        case ActId::Overgrowth: return 1;
        case ActId::Underdocks: return 1;
        case ActId::Hive:       return 2;
        case ActId::Glory:      return 3;
    }
    return 1;
}

inline int actNormalFloors(ActId a) noexcept {
    switch (a) {
        case ActId::Overgrowth: return 15;
        case ActId::Underdocks: return 15;
        case ActId::Hive:       return 14;
        case ActId::Glory:      return 13;
    }
    return 15;
}

inline bool parseActId(const std::string& s, ActId& out) noexcept {
    if (s == "overgrowth" || s == "Overgrowth" || s == "1a" || s == "1A") { out = ActId::Overgrowth; return true; }
    if (s == "underdocks" || s == "Underdocks" || s == "1b" || s == "1B") { out = ActId::Underdocks; return true; }
    if (s == "hive" || s == "Hive" || s == "2") { out = ActId::Hive; return true; }
    if (s == "glory" || s == "Glory" || s == "3") { out = ActId::Glory; return true; }
    return false;
}

enum class OrbType {
    Lightning = 0,
    Frost,
    Dark,
    Plasma,
    Glass
};

inline const char* orbTypeKey(OrbType t) noexcept {
    switch (t) {
        case OrbType::Lightning: return "lightning";
        case OrbType::Frost:     return "frost";
        case OrbType::Dark:      return "dark";
        case OrbType::Plasma:    return "plasma";
        case OrbType::Glass:     return "glass";
    }
    return "lightning";
}

inline const char* orbTypeNameCn(OrbType t) noexcept {
    switch (t) {
        case OrbType::Lightning: return "闪电";
        case OrbType::Frost:     return "冰霜";
        case OrbType::Dark:      return "黑暗";
        case OrbType::Plasma:    return "等离子";
        case OrbType::Glass:     return "琉璃";
    }
    return "闪电";
}

inline bool parseOrbType(const std::string& s, OrbType& out) noexcept {
    if (s == "lightning" || s == "Lightning" || s == "LIGHTNING_ORB") { out = OrbType::Lightning; return true; }
    if (s == "frost" || s == "Frost" || s == "FROST_ORB") { out = OrbType::Frost; return true; }
    if (s == "dark" || s == "Dark" || s == "DARK_ORB") { out = OrbType::Dark; return true; }
    if (s == "plasma" || s == "Plasma" || s == "PLASMA_ORB") { out = OrbType::Plasma; return true; }
    if (s == "glass" || s == "Glass" || s == "GLASS_ORB") { out = OrbType::Glass; return true; }
    return false;
}

enum class ElementType {
    None = 0,
    Anemo,
    Geo,
    Electro,
    Dendro,
    Hydro,
    Pyro,
    Cryo
};

inline const char* elementKey(ElementType e) noexcept {
    switch (e) {
        case ElementType::None:    return "None";
        case ElementType::Anemo:   return "Anemo";
        case ElementType::Geo:     return "Geo";
        case ElementType::Electro: return "Electro";
        case ElementType::Dendro:  return "Dendro";
        case ElementType::Hydro:   return "Hydro";
        case ElementType::Pyro:    return "Pyro";
        case ElementType::Cryo:    return "Cryo";
    }
    return "None";
}

inline const char* elementNameCn(ElementType e) noexcept {
    switch (e) {
        case ElementType::None:    return "";
        case ElementType::Anemo:   return "风";
        case ElementType::Geo:     return "岩";
        case ElementType::Electro: return "雷";
        case ElementType::Dendro:  return "草";
        case ElementType::Hydro:   return "水";
        case ElementType::Pyro:    return "火";
        case ElementType::Cryo:    return "冰";
    }
    return "";
}

inline bool parseElementType(const std::string& s, ElementType& out) noexcept {
    if (s.empty() || s == "None" || s == "none") { out = ElementType::None; return true; }
    if (s == "Anemo" || s == "anemo" || s == "风") { out = ElementType::Anemo; return true; }
    if (s == "Geo" || s == "geo" || s == "岩") { out = ElementType::Geo; return true; }
    if (s == "Electro" || s == "electro" || s == "雷") { out = ElementType::Electro; return true; }
    if (s == "Dendro" || s == "dendro" || s == "草") { out = ElementType::Dendro; return true; }
    if (s == "Hydro" || s == "hydro" || s == "水") { out = ElementType::Hydro; return true; }
    if (s == "Pyro" || s == "pyro" || s == "火") { out = ElementType::Pyro; return true; }
    if (s == "Cryo" || s == "cryo" || s == "冰") { out = ElementType::Cryo; return true; }
    return false;
}

enum class ElementalReactionType {
    Vaporize = 0,
    Melt,
    Overloaded,
    ElectroCharged,
    Superconduct,
    Swirl,
    Crystallize,
    Frozen,
    Shatter,
    Burning,
    Quicken,
    Aggravate,
    Spread,
    Bloom,
    Hyperbloom,
    Burgeon
};

inline const char* reactionNameCn(ElementalReactionType r) noexcept {
    switch (r) {
        case ElementalReactionType::Vaporize:       return "蒸发";
        case ElementalReactionType::Melt:           return "融化";
        case ElementalReactionType::Overloaded:     return "超载";
        case ElementalReactionType::ElectroCharged: return "感电";
        case ElementalReactionType::Superconduct:   return "超导";
        case ElementalReactionType::Swirl:          return "扩散";
        case ElementalReactionType::Crystallize:    return "结晶";
        case ElementalReactionType::Frozen:         return "冻结";
        case ElementalReactionType::Shatter:        return "碎冰";
        case ElementalReactionType::Burning:        return "燃烧";
        case ElementalReactionType::Quicken:        return "原激化";
        case ElementalReactionType::Aggravate:      return "超激化";
        case ElementalReactionType::Spread:         return "蔓激化";
        case ElementalReactionType::Bloom:          return "绽放";
        case ElementalReactionType::Hyperbloom:     return "超绽放";
        case ElementalReactionType::Burgeon:        return "烈绽放";
    }
    return "元素反应";
}

enum class CardType {
    Attack = 0,
    Skill,
    Power,
    Status,
    Curse,
    Quest
};

enum class CardRarity {
    Basic = 0,
    Common,
    Uncommon,
    Rare,
    Special,
    Curse,
    Event,
    Quest,
    Token,
    Ancient
};

enum class TargetType {
    None = 0,
    SingleEnemy,
    AllEnemies,
    Self,
    SingleAlly,
    AllAllies
};

enum class RoomType {
    Monster = 0,
    Elite,
    Rest,
    Shop,
    Treasure,
    Event,
    Boss
};

enum class MonsterTier {
    Normal = 0,
    Elite,
    Boss
};

enum class IntentType {
    Attack = 0,
    AttackDefend,
    AttackDebuff,
    AttackBuff,
    Defend,
    DefendBuff,
    Buff,
    Debuff,
    StrongDebuff,
    Sleep,
    Escape,
    Unknown,
    Summon,
    Stun
};

enum class PowerId {
    Strength = 0,
    Dexterity,
    Vulnerable,
    Weak,
    Frail,
    Ritual,
    Enrage,
    Metallicize,
    Barricade,
    DemonForm,
    SharpHide,
    CurlUp,
    Artifact,
    FlameBarrier,
    FeelNoPain,
    Combust,
    DarkEmbrace,
    LoseStrengthEot,
    NoDraw,
    SporeCloud,
    ModeShift,
    Sleeping,
    Poison,
    Accuracy,
    NoxiousFumes,
    InfiniteBlades,
    Blur,
    NextTurnBlock,
    NextTurnEnergy,
    NextTurnDraw,
    AfterImage,
    ThousandCuts,
    Envenom,
    GainStrengthEot,
    Doom,
    Thorns,
    Plow,
    Ringing,
    SteamEruption,
    Reanimate,
    ChildOfStars,
    SeekingEdge,
    Haunt,
    LichForm,
    Furnace,
    Genesis,
    NextTurnStars,
    SadisticNature,
    StarEmperor,
    Tank,
    BeaconOfHope,
    Flanking,
    PlatedArmor,
    Curiosity,
    TimeWarp,
    Unawakened,
    Fading,
    Explosive,
    Hex,
    Intangible,
    Focus,
    Aim,
    Impaled,
    Vigor,
    Buffer,
    EchoForm,
    CreativeAI,
    Electrodynamics,
    StaticDischarge,
    Loop,
    Storm,
    Heatsinks,
    HelloWorld,
    MachineLearning,
    BiasedCognition,
    LockOn,
    Plating,
    ElemPyro,
    ElemHydro,
    ElemCryo,
    ElemElectro,
    ElemDendro,
    ElemQuicken,
    ElemFrozen,
    ElemBurning,
    ElemFreezeImmune,
    ElementalMastery,
    LumineSwirlVuln,
    LumineDoubleSwirl,
    LumineGeoFortify,
    LumineElectroBurst,
    LumineResoundingThunder,
    LumineDendroMastery,
    LuminePyroThreshold,
    LuminePyroRefund,
    LumineCryoMastery,
    LumineReactionBlock,
    LumineLotusLamp,
    LuminePyroInfusion,
    LumineRockRetain,
    LuminePureLotus,
    LuminePrimordialPower,
    LumineStarResonance,
    LumineDoubleElem,
    Count
};

enum class RelicTier {
    Starter = 0,
    Common,
    Uncommon,
    Rare,
    Shop,
    Boss,
    Special,
    Ancient,
    Event
};

enum class PotionRarity {
    Common = 0,
    Uncommon,
    Rare,
    Special
};

enum class DamageType {
    Normal = 0, // Affected by Strength/Weak/Vulnerable/Block
    Thorns,     // Blocked by Block, NOT affected by Strength/Weak/Vulnerable
    HpLoss      // Direct HP loss, bypasses Block & modifiers
};

enum class CombatPhase {
    Init = 0,
    PlayerTurnStart,
    PlayerInput,
    ResolvingActions,
    WaitingForCardChoice,
    PlayerTurnEnd,
    EnemyTurn,
    Victory,
    Defeat
};

enum class CardChoicePurpose {
    DiscardFromHand = 0,
    ExhaustFromHand,
    UpgradeInHand,
    PutHandOnDrawTop,
    PutDiscardOnDrawTop
};

enum class RunPhase {
    MainMenu = 0,
    NeowBlessing,
    MapScreen,
    InCombat,
    PostCombatReward,
    RestSite,
    ShopScreen,
    TreasureRoom,
    EventRoom,
    Victory,
    Defeat
};

inline const char* cardTypeNameCn(CardType t) noexcept {
    switch (t) {
        case CardType::Attack: return "攻击";
        case CardType::Skill:  return "技能";
        case CardType::Power:  return "能力";
        case CardType::Status: return "状态";
        case CardType::Curse:  return "诅咒";
        case CardType::Quest:  return "任务";
    }
    return "未知";
}

inline const char* cardRarityNameCn(CardRarity r) noexcept {
    switch (r) {
        case CardRarity::Basic:    return "基础";
        case CardRarity::Common:   return "普通";
        case CardRarity::Uncommon: return "罕见";
        case CardRarity::Rare:     return "稀有";
        case CardRarity::Special:  return "特殊";
        case CardRarity::Curse:    return "诅咒";
        case CardRarity::Event:    return "事件";
        case CardRarity::Quest:    return "任务";
        case CardRarity::Token:    return "衍生";
        case CardRarity::Ancient:  return "先古";
    }
    return "未知";
}

inline const char* roomTypeNameCn(RoomType r) noexcept {
    switch (r) {
        case RoomType::Monster:  return "普通战斗";
        case RoomType::Elite:    return "精英战斗";
        case RoomType::Rest:     return "篝火营地";
        case RoomType::Shop:     return "神秘商人";
        case RoomType::Treasure: return "宝箱";
        case RoomType::Event:    return "未知事件";
        case RoomType::Boss:     return "首领";
    }
    return "未知";
}

inline const char* actNameCn(int act) noexcept {
    switch (act) {
        case 1: return "第一幕 · 密林";
        case 2: return "第二幕 · 巢穴";
        case 3: return "第三幕 · 荣耀";
        default: break;
    }
    return "高塔深处";
}

inline const char* powerNameCn(PowerId p) noexcept {
    switch (p) {
        case PowerId::Strength:        return "力量";
        case PowerId::Dexterity:       return "敏捷";
        case PowerId::Vulnerable:      return "易伤";
        case PowerId::Weak:            return "虚弱";
        case PowerId::Frail:           return "脆弱";
        case PowerId::Ritual:          return "仪式";
        case PowerId::Enrage:          return "激怒";
        case PowerId::Metallicize:     return "金属化";
        case PowerId::Barricade:       return "壁垒";
        case PowerId::DemonForm:       return "恶魔形态";
        case PowerId::SharpHide:       return "尖刺护壳";
        case PowerId::CurlUp:          return "蜷缩";
        case PowerId::Artifact:        return "人工制品";
        case PowerId::FlameBarrier:    return "火焰屏障";
        case PowerId::FeelNoPain:      return "无惧疼痛";
        case PowerId::Combust:         return "自燃";
        case PowerId::DarkEmbrace:     return "黑暗之拥";
        case PowerId::LoseStrengthEot: return "临时力量";
        case PowerId::NoDraw:          return "无法抽牌";
        case PowerId::SporeCloud:      return "孢子云";
        case PowerId::ModeShift:       return "模式切换";
        case PowerId::Sleeping:        return "沉睡";
        case PowerId::Poison:          return "中毒";
        case PowerId::Accuracy:        return "精准";
        case PowerId::NoxiousFumes:    return "毒雾";
        case PowerId::InfiniteBlades:  return "无限刀刃";
        case PowerId::Blur:            return "残影";
        case PowerId::NextTurnBlock:   return "下回合格挡";
        case PowerId::NextTurnEnergy:  return "下回合能量";
        case PowerId::NextTurnDraw:    return "下回合抽牌";
        case PowerId::AfterImage:      return "余像";
        case PowerId::ThousandCuts:    return "凌迟";
        case PowerId::Envenom:         return "涂毒";
        case PowerId::GainStrengthEot: return "力量恢复";
        case PowerId::Doom:            return "厄运";
        case PowerId::Thorns:          return "荆棘";
        case PowerId::Plow:            return "破阵蓄势";
        case PowerId::Ringing:         return "耳鸣";
        case PowerId::SteamEruption:   return "蒸汽蓄压";
        case PowerId::Reanimate:       return "亡灵复生";
        case PowerId::ChildOfStars:    return "星辰之子";
        case PowerId::SeekingEdge:     return "寻刃圣谕";
        case PowerId::Haunt:           return "幽魂萦绕";
        case PowerId::LichForm:        return "巫妖形态";
        case PowerId::Furnace:         return "星火熔炉";
        case PowerId::Genesis:         return "创星纪元";
        case PowerId::NextTurnStars:   return "下回合星辰";
        case PowerId::SadisticNature:  return "残虐天性";
        case PowerId::StarEmperor:     return "星皇降临";
        case PowerId::Tank:            return "钢铁守护";
        case PowerId::BeaconOfHope:    return "希望灯塔";
        case PowerId::Flanking:        return "侧翼夹击";
        case PowerId::PlatedArmor:     return "多层护甲";
        case PowerId::Curiosity:       return "好奇";
        case PowerId::TimeWarp:        return "时间扭曲";
        case PowerId::Unawakened:      return "未觉醒";
        case PowerId::Fading:          return "消逝";
        case PowerId::Explosive:       return "自爆倒计时";
        case PowerId::Hex:             return "妖术诅咒";
        case PowerId::Intangible:      return "无实体";
        case PowerId::Focus:           return "集中";
        case PowerId::Aim:             return "瞄准";
        case PowerId::Impaled:         return "穿刺";
        case PowerId::Vigor:           return "活力";
        case PowerId::Buffer:          return "缓冲";
        case PowerId::EchoForm:        return "回响形态";
        case PowerId::CreativeAI:      return "创造性AI";
        case PowerId::Electrodynamics: return "电动力学";
        case PowerId::StaticDischarge: return "静电释放";
        case PowerId::Loop:            return "循环";
        case PowerId::Storm:           return "雷暴";
        case PowerId::Heatsinks:       return "散热片";
        case PowerId::HelloWorld:      return "你好世界";
        case PowerId::MachineLearning: return "机器学习";
        case PowerId::BiasedCognition: return "偏差认知";
        case PowerId::LockOn:          return "锁定";
        case PowerId::Plating:         return "覆甲";
        case PowerId::ElemPyro:               return "火元素";
        case PowerId::ElemHydro:              return "水元素";
        case PowerId::ElemCryo:               return "冰元素";
        case PowerId::ElemElectro:            return "雷元素";
        case PowerId::ElemDendro:             return "草元素";
        case PowerId::ElemQuicken:            return "原激化";
        case PowerId::ElemFrozen:             return "冻结";
        case PowerId::ElemBurning:            return "燃烧";
        case PowerId::ElemFreezeImmune:       return "寒抗";
        case PowerId::ElementalMastery:       return "元素精通";
        case PowerId::LumineSwirlVuln:        return "纠缠信风";
        case PowerId::LumineDoubleSwirl:      return "革新旋风";
        case PowerId::LumineGeoFortify:       return "巍然青岩";
        case PowerId::LumineElectroBurst:     return "雷轰电转";
        case PowerId::LumineResoundingThunder:return "回响轰雷";
        case PowerId::LumineDendroMastery:    return "蔓生埜草";
        case PowerId::LuminePyroThreshold:    return "焰烈之槛";
        case PowerId::LuminePyroRefund:       return "未烬余火";
        case PowerId::LumineCryoMastery:      return "通明冽冰";
        case PowerId::LumineReactionBlock:    return "连锁反应";
        case PowerId::LumineLotusLamp:        return "草灯莲";
        case PowerId::LuminePyroInfusion:     return "永燃圣火";
        case PowerId::LumineRockRetain:       return "永世磐岩";
        case PowerId::LuminePureLotus:        return "净土莲华";
        case PowerId::LuminePrimordialPower:  return "原初之力";
        case PowerId::LumineStarResonance:    return "星海共鸣";
        case PowerId::LumineDoubleElem:       return "元素复诵";
        case PowerId::Count:           break;
    }
    return "状态";
}

inline const char* powerIconKey(PowerId p) noexcept {
    switch (p) {
        case PowerId::Strength:        return "power_strength";
        case PowerId::Dexterity:       return "power_dexterity";
        case PowerId::Vulnerable:      return "power_vulnerable";
        case PowerId::Weak:            return "power_weak";
        case PowerId::Frail:           return "power_frail";
        case PowerId::Ritual:          return "power_ritual";
        case PowerId::Enrage:          return "power_enrage";
        case PowerId::Metallicize:     return "power_metallicize";
        case PowerId::Barricade:       return "power_barricade";
        case PowerId::DemonForm:       return "power_demon_form";
        case PowerId::SharpHide:       return "power_sharp_hide";
        case PowerId::CurlUp:          return "power_curl_up";
        case PowerId::Artifact:        return "power_artifact";
        case PowerId::FlameBarrier:    return "power_flame_barrier";
        case PowerId::FeelNoPain:      return "power_feel_no_pain";
        case PowerId::Combust:         return "power_combust";
        case PowerId::DarkEmbrace:     return "power_dark_embrace";
        case PowerId::LoseStrengthEot: return "power_rage";
        case PowerId::NoDraw:          return "power_no_draw";
        case PowerId::SporeCloud:      return "power_spore_cloud";
        case PowerId::ModeShift:       return "power_mode_shift";
        case PowerId::Sleeping:        return "power_no_draw";
        case PowerId::Poison:          return "power_poison";
        case PowerId::Accuracy:        return "power_accuracy";
        case PowerId::NoxiousFumes:    return "power_noxious_fumes";
        case PowerId::InfiniteBlades:  return "power_infinite_blades";
        case PowerId::Blur:            return "power_blur";
        case PowerId::NextTurnBlock:   return "power_next_turn_block";
        case PowerId::NextTurnEnergy:  return "power_next_turn_energy";
        case PowerId::NextTurnDraw:    return "power_next_turn_draw";
        case PowerId::AfterImage:      return "power_after_image";
        case PowerId::ThousandCuts:    return "power_thousand_cuts";
        case PowerId::Envenom:         return "power_envenom";
        case PowerId::GainStrengthEot: return "power_gain_str_eot";
        case PowerId::Doom:            return "power_doom";
        case PowerId::Thorns:          return "power_thorns";
        case PowerId::Plow:            return "power_plow";
        case PowerId::Ringing:         return "power_ringing";
        case PowerId::SteamEruption:   return "power_steam_eruption";
        case PowerId::Reanimate:       return "power_reanimate";
        case PowerId::ChildOfStars:    return "power_child_of_stars";
        case PowerId::SeekingEdge:     return "power_seeking_edge";
        case PowerId::Haunt:           return "power_reanimate";
        case PowerId::LichForm:        return "power_doom";
        case PowerId::Furnace:         return "power_combust";
        case PowerId::Genesis:         return "power_child_of_stars";
        case PowerId::NextTurnStars:   return "power_next_turn_energy";
        case PowerId::SadisticNature:  return "power_enrage";
        case PowerId::StarEmperor:     return "power_seeking_edge";
        case PowerId::Tank:            return "power_barricade";
        case PowerId::BeaconOfHope:    return "power_blur";
        case PowerId::Flanking:        return "power_vulnerable";
        case PowerId::PlatedArmor:     return "power_metallicize";
        case PowerId::Curiosity:       return "power_enrage";
        case PowerId::TimeWarp:        return "power_ringing";
        case PowerId::Unawakened:      return "power_reanimate";
        case PowerId::Fading:          return "power_doom";
        case PowerId::Explosive:       return "power_combust";
        case PowerId::Hex:             return "power_ringing";
        case PowerId::Intangible:      return "power_blur";
        case PowerId::Focus:           return "power_child_of_stars";
        case PowerId::Aim:             return "power_accuracy";
        case PowerId::Impaled:         return "power_sharp_hide";
        case PowerId::Vigor:           return "power_strength";
        case PowerId::Buffer:          return "power_blur";
        case PowerId::EchoForm:        return "power_after_image";
        case PowerId::CreativeAI:      return "power_next_turn_draw";
        case PowerId::Electrodynamics: return "power_steam_eruption";
        case PowerId::StaticDischarge: return "power_combust";
        case PowerId::Loop:            return "power_mode_shift";
        case PowerId::Storm:           return "power_infinite_blades";
        case PowerId::Heatsinks:       return "power_dark_embrace";
        case PowerId::HelloWorld:      return "power_next_turn_draw";
        case PowerId::MachineLearning: return "power_next_turn_draw";
        case PowerId::BiasedCognition: return "power_enrage";
        case PowerId::LockOn:          return "power_vulnerable";
        case PowerId::Plating:         return "power_metallicize";
        case PowerId::ElemPyro:               return "power_elem_pyro";
        case PowerId::ElemHydro:              return "power_elem_hydro";
        case PowerId::ElemCryo:               return "power_elem_cryo";
        case PowerId::ElemElectro:            return "power_elem_electro";
        case PowerId::ElemDendro:             return "power_elem_dendro";
        case PowerId::ElemQuicken:            return "power_elem_quicken";
        case PowerId::ElemFrozen:             return "power_elem_frozen";
        case PowerId::ElemBurning:            return "power_elem_burning";
        case PowerId::ElemFreezeImmune:       return "power_elem_freeze_immune";
        case PowerId::ElementalMastery:       return "power_elem_mastery";
        case PowerId::LumineSwirlVuln:        return "power_elem_anemo";
        case PowerId::LumineDoubleSwirl:      return "power_elem_anemo";
        case PowerId::LumineGeoFortify:       return "power_elem_geo";
        case PowerId::LumineElectroBurst:     return "power_elem_electro";
        case PowerId::LumineResoundingThunder:return "power_elem_electro";
        case PowerId::LumineDendroMastery:    return "power_elem_dendro";
        case PowerId::LuminePyroThreshold:    return "power_elem_pyro";
        case PowerId::LuminePyroRefund:       return "power_elem_pyro";
        case PowerId::LumineCryoMastery:      return "power_elem_cryo";
        case PowerId::LumineReactionBlock:    return "power_elem_mastery";
        case PowerId::LumineLotusLamp:        return "power_elem_dendro";
        case PowerId::LuminePyroInfusion:     return "power_elem_pyro";
        case PowerId::LumineRockRetain:       return "power_elem_geo";
        case PowerId::LuminePureLotus:        return "power_elem_dendro";
        case PowerId::LuminePrimordialPower:  return "power_elem_mastery";
        case PowerId::LumineStarResonance:    return "power_elem_mastery";
        case PowerId::LumineDoubleElem:       return "power_elem_mastery";
        case PowerId::Count:           break;
    }
    return "power_strength";
}

inline bool isDebuffPower(PowerId p) noexcept {
    return p == PowerId::Vulnerable || p == PowerId::Weak || p == PowerId::Frail ||
           p == PowerId::NoDraw || p == PowerId::LoseStrengthEot || p == PowerId::Poison ||
           p == PowerId::Doom || p == PowerId::Ringing || p == PowerId::Hex ||
           p == PowerId::Flanking || p == PowerId::LockOn ||
           p == PowerId::ElemPyro || p == PowerId::ElemHydro || p == PowerId::ElemCryo ||
           p == PowerId::ElemElectro || p == PowerId::ElemDendro || p == PowerId::ElemQuicken ||
           p == PowerId::ElemFrozen || p == PowerId::ElemBurning;
}

} // namespace spire
