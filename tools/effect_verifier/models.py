from __future__ import annotations

from dataclasses import dataclass, field
from enum import Enum
import re
from typing import Any, Dict, List, Optional, Tuple


class CaseStatus(str, Enum):
    PASS = "PASS"
    FAIL = "FAIL"
    UNIMPLEMENTED = "UNIMPLEMENTED"
    SKIP = "SKIP"
    CRASH = "CRASH"


# Exact 77 PowerId enum entries from Classes/core/model/DeveloperApi.cpp & Types.h
# Tuple: (canonical_key, chinese_name, is_debuff)
BUILTIN_POWERS: List[Tuple[str, str, bool]] = [
    ("Strength", "力量", False),
    ("Dexterity", "敏捷", False),
    ("Vulnerable", "易伤", True),
    ("Weak", "虚弱", True),
    ("Frail", "脆弱", True),
    ("Ritual", "仪式", False),
    ("Enrage", "激怒", False),
    ("Metallicize", "金属化", False),
    ("Barricade", "壁垒", False),
    ("DemonForm", "恶魔形态", False),
    ("SharpHide", "尖刺护壳", False),
    ("CurlUp", "蜷缩", False),
    ("Artifact", "人工制品", False),
    ("FlameBarrier", "火焰屏障", False),
    ("FeelNoPain", "无惧疼痛", False),
    ("Combust", "自燃", False),
    ("DarkEmbrace", "黑暗之拥", False),
    ("LoseStrengthEot", "临时力量", True),
    ("NoDraw", "无法抽牌", True),
    ("SporeCloud", "孢子云", False),
    ("ModeShift", "模式切换", False),
    ("Sleeping", "沉睡", False),
    ("Poison", "中毒", True),
    ("Accuracy", "精准", False),
    ("NoxiousFumes", "毒雾", False),
    ("InfiniteBlades", "无限刀刃", False),
    ("Blur", "残影", False),
    ("NextTurnBlock", "下回合格挡", False),
    ("NextTurnEnergy", "下回合能量", False),
    ("NextTurnDraw", "下回合抽牌", False),
    ("AfterImage", "余像", False),
    ("ThousandCuts", "凌迟", False),
    ("Envenom", "涂毒", False),
    ("GainStrengthEot", "力量恢复", False),
    ("Doom", "厄运", True),
    ("Thorns", "荆棘", False),
    ("Plow", "破阵蓄势", False),
    ("Ringing", "耳鸣", True),
    ("SteamEruption", "蒸汽蓄压", False),
    ("Reanimate", "亡灵复生", False),
    ("ChildOfStars", "星辰之子", False),
    ("SeekingEdge", "寻刃圣谕", False),
    ("Haunt", "幽魂萦绕", False),
    ("LichForm", "巫妖形态", False),
    ("Furnace", "星火熔炉", False),
    ("Genesis", "创星纪元", False),
    ("NextTurnStars", "下回合星辰", False),
    ("SadisticNature", "残虐天性", False),
    ("StarEmperor", "星皇降临", False),
    ("Tank", "钢铁守护", False),
    ("BeaconOfHope", "希望灯塔", False),
    ("Flanking", "侧翼夹击", True),
    ("PlatedArmor", "多层护甲", False),
    ("Curiosity", "好奇", False),
    ("TimeWarp", "时间扭曲", False),
    ("Unawakened", "未觉醒", False),
    ("Fading", "消逝", False),
    ("Explosive", "自爆倒计时", False),
    ("Hex", "妖术诅咒", True),
    ("Intangible", "无实体", False),
    ("Focus", "集中", False),
    ("Aim", "瞄准", False),
    ("Impaled", "穿刺", False),
    ("Vigor", "活力", False),
    ("Buffer", "缓冲", False),
    ("EchoForm", "回响形态", False),
    ("CreativeAI", "创造性AI", False),
    ("Electrodynamics", "电动力学", False),
    ("StaticDischarge", "静电释放", False),
    ("Loop", "循环", False),
    ("Storm", "雷暴", False),
    ("Heatsinks", "散热片", False),
    ("HelloWorld", "你好世界", False),
    ("MachineLearning", "机器学习", False),
    ("BiasedCognition", "偏差认知", False),
    ("LockOn", "锁定", True),
    ("Plating", "覆甲", False),
    ("ElemPyro", "火元素", True),
    ("ElemHydro", "水元素", True),
    ("ElemCryo", "冰元素", True),
    ("ElemElectro", "雷元素", True),
    ("ElemDendro", "草元素", True),
    ("ElemQuicken", "原激化", True),
    ("ElemFrozen", "冻结", True),
    ("ElemBurning", "燃烧", True),
    ("ElemFreezeImmune", "寒抗", False),
    ("ElementalMastery", "元素精通", False),
    ("LumineSwirlVuln", "纠缠信风", False),
    ("LumineDoubleSwirl", "革新旋风", False),
    ("LumineGeoFortify", "巍然青岩", False),
    ("LumineElectroBurst", "雷轰电转", False),
    ("LumineResoundingThunder", "回响轰雷", False),
    ("LumineDendroMastery", "蔓生埜草", False),
    ("LuminePyroThreshold", "焰烈之槛", False),
    ("LuminePyroRefund", "未烬余火", False),
    ("LumineCryoMastery", "通明冽冰", False),
    ("LumineReactionBlock", "连锁反应", False),
    ("LumineLotusLamp", "草灯莲", False),
    ("LuminePyroInfusion", "永燃圣火", False),
    ("LumineRockRetain", "永世磐岩", False),
    ("LuminePureLotus", "净土莲华", False),
    ("LuminePrimordialPower", "原初之力", False),
    ("LumineStarResonance", "星海共鸣", False),
    ("LumineDoubleElem", "元素复诵", False),
]


def norm_key(raw: str) -> str:
    return re.sub(r"[_\-\s]", "", raw).lower()


CN_TO_POWER_KEY: Dict[str, str] = {cn: key for key, cn, _ in BUILTIN_POWERS}
NORM_TO_POWER_KEY: Dict[str, str] = {norm_key(key): key for key, _, _ in BUILTIN_POWERS}
POWER_KEY_TO_CN: Dict[str, str] = {key: cn for key, cn, _ in BUILTIN_POWERS}
POWER_KEY_IS_DEBUFF: Dict[str, bool] = {key: deb for key, _, deb in BUILTIN_POWERS}

POWER_ALIASES: Dict[str, str] = {
    "str": "Strength",
    "dex": "Dexterity",
    "vuln": "Vulnerable",
    "vul": "Vulnerable",
    "wk": "Weak",
    "frl": "Frail",
    "psn": "Poison",
    "art": "Artifact",
    "thn": "Thorns",
    "int": "Intangible",
    "rit": "Ritual",
    "bar": "Barricade",
    "met": "Metallicize",
    "foc": "Focus",
    "buf": "Buffer",
    "dm": "Doom",
    "pl": "Plating",
    "pa": "PlatedArmor",
    "enr": "Enrage",
    "cur": "Curiosity",
    "slp": "Sleeping",
    "tw": "TimeWarp",
    "losestr": "LoseStrengthEot",
    "losestrength": "LoseStrengthEot",
    "gainstr": "GainStrengthEot",
    "gainstrength": "GainStrengthEot",
    "ntb": "NextTurnBlock",
    "nte": "NextTurnEnergy",
    "ntd": "NextTurnDraw",
    "nts": "NextTurnStars",
}


def resolve_builtin_power_key(raw: str) -> Optional[str]:
    if not raw:
        return None
    if raw in CN_TO_POWER_KEY:
        return CN_TO_POWER_KEY[raw]
    nk = norm_key(raw)
    if nk in NORM_TO_POWER_KEY:
        return NORM_TO_POWER_KEY[nk]
    return POWER_ALIASES.get(nk)


def normalize_power_name(raw: str) -> str:
    return resolve_builtin_power_key(raw) or raw


HERO_CODE_MAP: Dict[str, str] = {
    "Ironclad": "i",
    "Silent": "s",
    "Necrobinder": "n",
    "Regent": "r",
    "Defect": "d",
    "Fool": "f",
    "Lumine": "l",
    "Colorless": "i",
    "Curse": "i",
    "Status": "i",
    "Quest": "i",
    "Event": "i",
    "Token": "i",
    "All": "i",
}


@dataclass
class HandCardSnapshot:
    index: int
    def_id: str
    upgraded: bool = False
    cost: int = 0
    x_cost: bool = False
    star_cost: int = 0
    target: str = "N"
    preview_dmg: int = 0
    preview_blk: int = 0
    unplayable: bool = False


@dataclass
class MonsterSnapshot:
    index: int
    def_id: str
    hp: int = 0
    max_hp: int = 0
    blk: int = 0
    intent: str = "?"
    intent_locked: bool = False
    impaled: int = 0
    powers: Dict[str, int] = field(default_factory=dict)


@dataclass
class PlayerSnapshot:
    uid: int = 1
    hero: str = "Ironclad"
    hp: int = 0
    max_hp: int = 0
    blk: int = 0
    energy: int = 0
    max_energy: int = 0
    stars: int = 0
    osty_hp: int = 0
    osty_max_hp: int = 0
    forge: int = 0
    orb_count: int = 0
    orb_slots: int = 0
    orbs: List[str] = field(default_factory=list)
    arrows: int = 0
    max_arrows: int = 0
    aim: int = 0
    gold: int = 0
    potion_count: int = 0
    max_potion_slots: int = 3
    relics: Dict[str, int] = field(default_factory=dict)  # id -> counter (-1 if none)
    relic_list: List[str] = field(default_factory=list)


@dataclass
class StateSnapshot:
    phase: str = "MENU"
    act: int = 1
    act_id: str = "overgrowth"
    floor: int = 0
    asc: int = 0
    ancient_id: str = ""
    god: bool = False
    custom_arena: bool = False
    player: PlayerSnapshot = field(default_factory=PlayerSnapshot)
    turn: int = 0
    combat_state: str = ""
    draw_count: int = 0
    discard_count: int = 0
    exhaust_count: int = 0
    played_this_turn: int = 0
    limit_flag: str = ""
    player_powers: Dict[str, int] = field(default_factory=dict)
    monsters: Dict[int, MonsterSnapshot] = field(default_factory=dict)
    hand: List[HandCardSnapshot] = field(default_factory=list)
    potions: List[Tuple[int, str, str]] = field(default_factory=list)
    pick_active: bool = False
    pick_count: int = 0
    pick_purpose: str = ""
    pick_candidates: List[str] = field(default_factory=list)
    event_id: str = ""
    event_title: str = ""
    event_done: bool = False
    event_summary: str = ""
    event_choices: List[Tuple[int, str, bool, str]] = field(default_factory=list)
    pick_deck_op: str = ""
    pick_deck_cards: List[str] = field(default_factory=list)

    def hand_index_of(self, card_id: str, upgraded: Optional[bool] = None) -> Optional[int]:
        for c in reversed(self.hand):
            if c.def_id == card_id and (upgraded is None or c.upgraded == upgraded):
                return c.index
        return None

    def total_enemy_hp(self) -> int:
        return sum(m.hp for m in self.monsters.values())

    def total_enemy_blk(self) -> int:
        return sum(m.blk for m in self.monsters.values())

    def total_enemy_impaled(self) -> int:
        return sum(m.impaled for m in self.monsters.values())

    def living_monster_count(self) -> int:
        return len(self.monsters)

    def all_enemy_power(self, key: str) -> int:
        nk = normalize_power_name(key)
        return sum(m.powers.get(nk, 0) for m in self.monsters.values())

    def player_power(self, key: str) -> int:
        nk = normalize_power_name(key)
        return self.player_powers.get(nk, 0)


@dataclass
class CommandResult:
    ok: bool
    ok_lines: List[str] = field(default_factory=list)
    err_lines: List[str] = field(default_factory=list)
    ev_tokens: List[str] = field(default_factory=list)
    state: Optional[StateSnapshot] = None
    raw_lines: List[str] = field(default_factory=list)
    crashed: bool = False
    timed_out: bool = False

    def ev_relics(self) -> List[str]:
        return [t[4:] for t in self.ev_tokens if t.startswith("rel:")]

    def has_ev_prefix(self, prefix: str) -> bool:
        return any(t.startswith(prefix) for t in self.ev_tokens)


@dataclass
class TestCaseResult:
    case_id: str
    suite: str
    entity_id: str
    name: str
    status: CaseStatus
    summary: str
    expected: str = ""
    actual: str = ""
    commands: List[str] = field(default_factory=list)
    replay_cmd: str = ""
    details: Dict[str, Any] = field(default_factory=dict)
    duration_ms: float = 0.0

    def to_dict(self) -> Dict[str, Any]:
        return {
            "case_id": self.case_id,
            "suite": self.suite,
            "entity_id": self.entity_id,
            "name": self.name,
            "status": self.status.value,
            "summary": self.summary,
            "expected": self.expected,
            "actual": self.actual,
            "commands": self.commands,
            "replay_cmd": self.replay_cmd,
            "details": self.details,
            "duration_ms": round(self.duration_ms, 2),
        }
