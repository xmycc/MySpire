#!/usr/bin/env python3
"""
Compile Wave 1 STS2 research JSONs into production Resources/data/*.json tables.

Reads (read-only):
  scratch/sts2_research/{powers,cards_sts2,relics_sts2,potions_sts2,
                         acts_monsters_map,ancients_sts2,events_sts2,
                         achievements_sts2,characters_mechanics}.json

Writes (UTF-8, schema-compliant for ContentDatabase.cpp):
  Resources/data/powers.json
  Resources/data/cards.json
  Resources/data/relics.json
  Resources/data/potions.json
  Resources/data/monsters.json
  Resources/data/encounters.json
  Resources/data/ancients.json
  Resources/data/events.json
  Resources/data/achievements.json

Usage:
  python tools/import_sts2_data.py
"""

from __future__ import annotations

import json
import re
import sys
from pathlib import Path
from typing import Any, Dict, List, Optional, Set, Tuple

sys.stdout.reconfigure(encoding="utf-8")

SCRIPT_DIR = Path(__file__).resolve().parent
PROJECT_ROOT = SCRIPT_DIR.parent
RESOURCES_DIR = PROJECT_ROOT / "Resources"
DATA_DIR = RESOURCES_DIR / "data"
IMAGES_DIR = RESOURCES_DIR / "images"

RESEARCH_DIR = Path(
    r"C:\Users\XMY\.gemini\antigravity\brain\a09e3d22-7d29-45b0-8edf-34da117c72d2\scratch\sts2_research"
)

# Canonical C++ PowerId names from DeveloperApi.cpp kPowerTable
CPP_POWER_NAMES: List[str] = [
    "Strength", "Dexterity", "Vulnerable", "Weak", "Frail", "Ritual", "Enrage",
    "Metallicize", "Barricade", "DemonForm", "SharpHide", "CurlUp", "Artifact",
    "FlameBarrier", "FeelNoPain", "Combust", "DarkEmbrace", "LoseStrengthEot",
    "NoDraw", "SporeCloud", "ModeShift", "Sleeping", "Poison", "Accuracy",
    "NoxiousFumes", "InfiniteBlades", "Blur", "NextTurnBlock", "NextTurnEnergy",
    "NextTurnDraw", "AfterImage", "ThousandCuts", "Envenom", "GainStrengthEot",
    "Doom", "Thorns", "Plow", "Ringing", "SteamEruption", "Reanimate",
    "ChildOfStars", "SeekingEdge", "Haunt", "LichForm", "Furnace", "Genesis",
    "NextTurnStars", "SadisticNature", "StarEmperor", "Tank", "BeaconOfHope",
    "Flanking", "PlatedArmor", "Curiosity", "TimeWarp", "Unawakened", "Fading",
    "Explosive", "Hex", "Intangible", "Focus", "Aim", "Impaled", "Vigor",
    "Buffer", "EchoForm", "CreativeAI", "Electrodynamics", "StaticDischarge",
    "Loop", "Storm", "Heatsinks", "HelloWorld", "MachineLearning",
    "BiasedCognition", "LockOn", "Plating",
]

# Build normalized lookup key -> canonical C++ PowerId name
def _norm_key(s: str) -> str:
    return re.sub(r"[^a-z0-9]", "", s.lower())

POWER_CANON_MAP: Dict[str, str] = {_norm_key(p): p for p in CPP_POWER_NAMES}
POWER_CANON_MAP.update({
    "asleep": "Sleeping",
    "platedarmor": "PlatedArmor",
    "afterimage": "AfterImage",
    "childofthestars": "ChildOfStars",
    "seekingedge": "SeekingEdge",
    "feelNopain".lower(): "FeelNoPain",
    "darkembrace": "DarkEmbrace",
    "demonform": "DemonForm",
    "creativeai": "CreativeAI",
    "echoform": "EchoForm",
    "infiniteblades": "InfiniteBlades",
    "noxiousfumes": "NoxiousFumes",
    "helloworld": "HelloWorld",
    "machinelearning": "MachineLearning",
    "biasedcognition": "BiasedCognition",
    "lockon": "LockOn",
    "steameruption": "SteamEruption",
    "sporecloud": "SporeCloud",
    "modeshift": "ModeShift",
    "sharphide": "SharpHide",
    "curlup": "CurlUp",
    "flamebarrier": "FlameBarrier",
    "beaconofhope": "BeaconOfHope",
    "sadisticnature": "SadisticNature",
    "staremperor": "StarEmperor",
    "timewarp": "TimeWarp",
    "thousandcuts": "ThousandCuts",
    "nextturnblock": "NextTurnBlock",
    "nextturnenergy": "NextTurnEnergy",
    "nextturndraw": "NextTurnDraw",
    "nextturnstars": "NextTurnStars",
    "losestrengtheot": "LoseStrengthEot",
    "gainstrengtheot": "GainStrengthEot",
    "nodraw": "NoDraw",
    "lichform": "LichForm",
    "staticdischarge": "StaticDischarge",
    # Official STS2 power aliases used in research cards/monsters
    "caltrops": "Thorns",
    "madsciencecurious": "curious",
    "madscienceimprovement": "improvement",
    "shrink": "shrink_enemy",
})

# Redundant self-power marker ops in research cards whose real effect is already
# emitted as a direct op (add_orb_slot / gain_arrow).
SKIP_CARD_POWER_MARKERS: Set[str] = {"capacitor", "quiver"}

# Relic (id, hook) pairs already hardcoded in Classes/core/model/Relic.cpp
# to prevent double-triggering when RelicHooks runs both declarative triggers and C++ code.
HARDCODED_RELIC_HOOKS: Set[Tuple[str, str]] = {
    ("strawberry", "onObtain"),
    ("chosen_cheese", "onObtain"),
    ("big_mushroom", "onObtain"),
    ("big_mushroom", "onCombatStart"),
    ("philosophers_stone", "onObtain"),
    ("velvet_choker", "onObtain"),
    ("tiny_house", "onObtain"),
    ("anchor", "onCombatStart"),
    ("akabeko", "onCombatStart"),
    ("bag_of_marbles", "onCombatStart"),
    ("vajra", "onCombatStart"),
    ("oddly_smooth_stone", "onCombatStart"),
    ("lantern", "onCombatStart"),
    ("ring_of_the_snake", "onCombatStart"),
    ("bag_of_preparation", "onCombatStart"),
    ("blood_vial", "onCombatStart"),
    ("bronze_scales", "onCombatStart"),
    ("crown_of_stars", "onCombatStart"),
    ("divine_right", "onCombatStart"),
    ("divine_destiny", "onCombatStart"),
    ("phylactery_unbound", "onCombatStart"),
    ("cracked_core", "onCombatStart"),
    ("infused_core", "onCombatStart"),
    ("song_bow", "onCombatStart"),
    ("storyteller", "onCombatStart"),
    ("fencing_manual", "onCombatStart"),
    ("philosophers_stone", "onCombatStart"),
    ("slavers_collar", "onCombatStart"),
    ("pen_nib", "onCombatStart"),
    ("bound_phylactery", "onTurnStart"),
    ("phylactery_unbound", "onTurnStart"),
    ("ring_of_the_drake", "onTurnStart"),
    ("horn_cleat", "onTurnStart"),
    ("slavers_collar", "onTurnStart"),
    ("orichalcum", "onTurnEnd"),
    ("storyteller", "onTurnEnd"),
    ("lunar_pastry", "onTurnEnd"),
    ("art_of_war", "onTurnEnd"),
    ("burning_blood", "onVictory"),
    ("black_blood", "onVictory"),
    ("meat_on_the_bone", "onVictory"),
}

ACT_ID_TO_NUM: Dict[str, int] = {
    "overgrowth": 1,
    "underdocks": 1,
    "hive": 2,
    "glory": 3,
}

# Supported card effect ops in DeveloperApi::executeDeclarativeCardEffects
CARD_OP_MAP: Dict[str, str] = {
    "apply_self_power": "apply_power_self",
    "apply_power_self": "apply_power_self",
    "apply_power": "apply_power_target",
    "apply_power_target": "apply_power_target",
    "apply_power_all": "apply_power_all",
    "add_card": "add_temp_card",
    "add_temp_card": "add_temp_card",
    "discard_hand": "discard_random",
    "discard_random": "discard_random",
    "exhaust_hand": "exhaust_random",
    "exhaust_random": "exhaust_random",
    "damage": "damage",
    "damage_all": "damage_all",
    "damage_random": "damage_random",
    "block": "block",
    "draw": "draw",
    "gain_energy": "gain_energy",
    "gain_stars": "gain_stars",
    "heal": "heal",
    "summon_osty": "summon_osty",
    "forge": "forge",
    "lose_hp": "lose_hp",
    "upgrade_hand": "upgrade_hand",
    "channel_orb": "channel_orb",
    "evoke_orb": "evoke_orb",
    "add_orb_slot": "add_orb_slot",
    "shoot_arrow": "shoot_arrow",
    "dislodge_arrow": "dislodge_arrow",
    "gain_arrow": "gain_arrow",
    "gain_gold": "gain_gold",
    "osty_attack": "osty_attack",
    "scry_top": "scry_top",
    "enchant_card": "enchant_card",
}

RELIC_HOOK_MAP: Dict[str, Tuple[str, int]] = {
    "on_pickup": ("onObtain", 0),
    "onObtain": ("onObtain", 0),
    "combat_start": ("onCombatStart", 0),
    "onCombatStart": ("onCombatStart", 0),
    "turn_start": ("onTurnStart", 0),
    "onTurnStart": ("onTurnStart", 0),
    "turn_1": ("onTurnStart", 1),
    "turn_end": ("onTurnEnd", 0),
    "onTurnEnd": ("onTurnEnd", 0),
    "combat_end": ("onVictory", 0),
    "onVictory": ("onVictory", 0),
}

RELIC_OBTAIN_OP_MAP: Dict[str, str] = {
    "gain_max_hp": "increase_max_hp",
    "increase_max_hp": "increase_max_hp",
    "gain_gold": "gain_gold",
    "heal": "heal",
}

RELIC_VICTORY_OP_MAP: Dict[str, str] = {
    "heal": "heal",
}

RELIC_COMBAT_OP_MAP: Dict[str, str] = {
    "gain_block": "block",
    "block": "block",
    "draw": "draw",
    "gain_energy": "gain_energy",
    "gain_stars": "gain_stars",
    "heal": "heal",
    "summon": "summon_osty",
    "summon_osty": "summon_osty",
    "forge": "forge",
    "apply_self_power": "apply_power_self",
    "gain_power": "apply_power_self",
    "apply_power_self": "apply_power_self",
    "apply_power_all_enemies": "apply_power_all",
    "apply_power_all": "apply_power_all",
    "deal_damage_all": "damage_all",
    "damage_all": "damage_all",
    "add_temp_card": "add_temp_card",
    "channel_orb": "channel_orb",
    "evoke_orb": "evoke_orb",
    "gain_orb_slots": "add_orb_slot",
    "add_orb_slot": "add_orb_slot",
    "gain_arrow": "gain_arrow",
    "gain_gold": "gain_gold",
}

ALLOWED_INTENTS: Set[str] = {
    "Attack", "AttackDefend", "AttackDebuff", "AttackBuff",
    "Defend", "DefendBuff", "Buff", "Debuff", "StrongDebuff",
    "Sleep", "Escape", "Unknown", "Summon", "Stun",
}

WIKI_TEMPLATE_RE = re.compile(r"\{\{[^}]*\}\}")
WIKI_LINK_RE = re.compile(r"\[\[(?:[^\]|]*\|)?([^\]]+)\]\]")


def sanitize_text(s: Any) -> str:
    if not isinstance(s, str):
        return ""
    out = WIKI_TEMPLATE_RE.sub("", s)
    out = WIKI_LINK_RE.sub(r"\1", out)
    out = out.replace("'''", "").replace("''", "")
    return out.strip()


def load_json(path: Path) -> Any:
    with path.open("r", encoding="utf-8") as f:
        return json.load(f)


def write_json(path: Path, data: Any) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    tmp = path.with_suffix(path.suffix + ".tmp")
    with tmp.open("w", encoding="utf-8", newline="\n") as f:
        json.dump(data, f, ensure_ascii=False, indent=2)
        f.write("\n")
    tmp.replace(path)


def scan_image_stems(subdir: str) -> Set[str]:
    folder = IMAGES_DIR / subdir
    if not folder.exists():
        return set()
    return {p.stem for p in folder.iterdir() if p.is_file() and p.suffix.lower() == ".png"}


def canonical_power_name(raw: str) -> str:
    s = raw.strip()
    if not s:
        return ""
    return POWER_CANON_MAP.get(_norm_key(s), s)


def extract_builtin_monster_ais() -> Set[str]:
    mai_path = PROJECT_ROOT / "Classes" / "core" / "model" / "MonsterAI.cpp"
    txt = mai_path.read_text(encoding="utf-8")
    return set(re.findall(r'reg\.registerType<\w+>\("([^"]+)"\)', txt))


def collect_referenced_legacy_ids() -> Dict[str, Set[str]]:
    """Scan Classes/ and tests/ for quoted string literals referencing legacy IDs."""
    cpp_texts: List[str] = []
    for folder in ("Classes", "tests"):
        base = PROJECT_ROOT / folder
        if not base.exists():
            continue
        for ext in ("*.h", "*.hpp", "*.cpp"):
            for fp in base.rglob(ext):
                cpp_texts.append(fp.read_text(encoding="utf-8", errors="ignore"))
    blob = "\n".join(cpp_texts)
    quoted = set(re.findall(r'"([A-Za-z0-9_.\-]+)"', blob))
    return {"quoted": quoted}


def compile_powers(valid_icons: Set[str]) -> List[Dict[str, Any]]:
    raw_powers = load_json(RESEARCH_DIR / "powers.json")
    out: List[Dict[str, Any]] = []
    for p in raw_powers:
        icon = str(p.get("icon", "power_strength")).strip()
        if icon not in valid_icons:
            icon = "power_strength"
        out.append({
            "id": str(p["id"]).strip(),
            "enName": sanitize_text(p.get("enName", "")),
            "name": sanitize_text(p.get("name", p["id"])),
            "category": str(p.get("category", "Common")).strip() or "Common",
            "isDebuff": bool(p.get("isDebuff", False)),
            "stackType": str(p.get("stackType", "amount")).strip() or "amount",
            "hook": str(p.get("hook", "passive")).strip() or "passive",
            "icon": icon,
            "desc": sanitize_text(p.get("desc", "")),
        })
    return out


def _normalize_card_target(raw: str) -> str:
    if raw == "RandomEnemy":
        return "AllEnemies"
    if raw == "Ally":
        return "SingleAlly"
    if raw == "Passive":
        return "None"
    if raw in ("None", "SingleEnemy", "AllEnemies", "Self", "SingleAlly", "AllAllies"):
        return raw
    return "Self"


def _normalize_dest(raw: Any) -> str:
    s = str(raw or "").strip().lower()
    if s == "hand":
        return "Hand"
    if s in ("draw", "drawtop", "draw_top"):
        return "DrawTop"
    if s in ("drawrandom", "draw_random"):
        return "DrawRandom"
    return "Discard"


def _convert_card_effects(card: Dict[str, Any], raw_effects: List[Dict[str, Any]]) -> List[Dict[str, Any]]:
    out: List[Dict[str, Any]] = []
    base_dmg = int(card.get("damage", 0) or 0)
    upg_dmg = int(card.get("upgradedDamage", base_dmg) or 0)
    base_blk = int(card.get("block", 0) or 0)
    upg_blk = int(card.get("upgradedBlock", base_blk) or 0)

    for eff in raw_effects:
        if not isinstance(eff, dict):
            continue
        raw_op = str(eff.get("op", "")).strip()
        if raw_op == "apply_power" and eff.get("all"):
            op = "apply_power_all"
        else:
            op = CARD_OP_MAP.get(raw_op, "")
        if not op:
            continue

        val_raw = eff.get("amount", eff.get("value", 0))
        value = int(val_raw) if isinstance(val_raw, (int, float)) else 0
        upg_raw = eff.get("upgradedAmount", eff.get("upgradedValue", value))
        upgraded_value = int(upg_raw) if isinstance(upg_raw, (int, float)) else value

        hits_raw = eff.get("hits", 1)
        hits = max(1, int(hits_raw) if isinstance(hits_raw, (int, float)) else 1)
        uhits_raw = eff.get("upgradedHits", hits)
        upgraded_hits = max(1, int(uhits_raw) if isinstance(uhits_raw, (int, float)) else hits)

        param = ""
        if op.startswith("apply_power_") and eff.get("power"):
            raw_pw = str(eff["power"]).strip()
            if _norm_key(raw_pw) in SKIP_CARD_POWER_MARKERS:
                continue
            param = canonical_power_name(raw_pw)
        elif op == "channel_orb" and eff.get("orb"):
            param = str(eff["orb"]).strip().lower()
        elif op == "add_temp_card" and eff.get("cardId"):
            param = str(eff["cardId"]).strip()
        elif op == "enchant_card" and eff.get("enchant"):
            param = str(eff["enchant"]).strip()
        elif eff.get("param"):
            param = str(eff["param"]).strip()

        dest = _normalize_dest(eff.get("destination", eff.get("dest", "Discard")))

        use_card_stat = bool(eff.get("useCardStat", False))
        if not use_card_stat:
            if op == "damage" and base_dmg > 0 and value == base_dmg and upgraded_value == upg_dmg:
                use_card_stat = True
            elif op == "block" and base_blk > 0 and value == base_blk and upgraded_value == upg_blk:
                use_card_stat = True

        spec: Dict[str, Any] = {
            "op": op,
            "value": value,
            "upgradedValue": upgraded_value,
            "hits": hits,
            "upgradedHits": upgraded_hits,
        }
        if param:
            spec["param"] = param
        if op == "add_temp_card":
            spec["dest"] = dest
        if use_card_stat:
            spec["useCardStat"] = True
        out.append(spec)
    return out


BUILTIN_CARD_STAT_FIXUPS: Dict[str, Dict[str, Any]] = {
    "cloak_and_dagger": {"magic": 1, "upgradedMagic": 2},
    "blur": {"magic": 1, "upgradedMagic": 1},
    "infinite_blades": {"magic": 1, "upgradedMagic": 1},
    "noxious_fumes": {"magic": 2, "upgradedMagic": 3},
    "after_image": {"block": 0, "upgradedBlock": 0, "magic": 1, "upgradedMagic": 1},
    "envenom": {"magic": 1, "upgradedMagic": 2},
    "caltrops": {"damage": 0, "upgradedDamage": 0, "magic": 3, "upgradedMagic": 5},
    "malaise": {"magic": 0, "upgradedMagic": 1},
    "rampage": {"magic": 5, "upgradedMagic": 8},
    "flame_barrier": {"damage": 0, "upgradedDamage": 0, "magic": 4, "upgradedMagic": 6},
    "feel_no_pain": {"block": 0, "upgradedBlock": 0, "magic": 3, "upgradedMagic": 4},
    "feed": {"magic": 3, "upgradedMagic": 4},
    "demon_form": {"magic": 3, "upgradedMagic": 4},
    "severance": {"magic": 1, "upgradedMagic": 1},
    "seance": {"magic": 1, "upgradedMagic": 1},
    "blight_strike": {"magic": 9, "upgradedMagic": 11},
    "grave_ward": {"magic": 1, "upgradedMagic": 1},
    "bone_shards": {"magic": 3, "upgradedMagic": 4},
    "glimpse_beyond": {"magic": 3, "upgradedMagic": 3},
    "reflect": {"magic": 15, "upgradedMagic": 20},
    "child_of_stars": {"block": 0, "upgradedBlock": 0, "magic": 2, "upgradedMagic": 3},
    "monologue": {"magic": 1, "upgradedMagic": 1},
    "genesis": {"magic": 2, "upgradedMagic": 3},
    "discovery": {"magic": 1, "upgradedMagic": 1},
    "beacon_of_hope": {"magic": 1, "upgradedMagic": 1},
}


def compile_cards(valid_arts: Set[str], quoted_refs: Set[str]) -> Tuple[List[Dict[str, Any]], int, int]:
    raw_cards = load_json(RESEARCH_DIR / "cards_sts2.json")
    old_cards = load_json(DATA_DIR / "cards.json")

    out: List[Dict[str, Any]] = []
    seen_ids: Set[str] = set()

    for c in raw_cards:
        cid = str(c["id"]).strip()
        seen_ids.add(cid)
        preferred_art = f"art_{cid}"
        art = preferred_art if preferred_art in valid_arts else str(c.get("art", "art_strike")).strip()
        if art not in valid_arts:
            art = "art_strike"
        desc = sanitize_text(c.get("desc", "")) or sanitize_text(c.get("descEn", "")) or cid
        upg_desc = sanitize_text(c.get("upgradedDesc", "")) or desc
        cost = int(c.get("cost", 0) if isinstance(c.get("cost"), (int, float)) else 0)
        upg_cost = int(c.get("upgradedCost", cost) if isinstance(c.get("upgradedCost"), (int, float)) else cost)
        star_cost = int(c.get("starCost", 0) if isinstance(c.get("starCost"), (int, float)) else 0)
        upg_star_cost = int(c.get("upgradedStarCost", star_cost) if isinstance(c.get("upgradedStarCost"), (int, float)) else star_cost)
        damage = int(c.get("damage", 0) if isinstance(c.get("damage"), (int, float)) else 0)
        upg_damage = int(c.get("upgradedDamage", damage) if isinstance(c.get("upgradedDamage"), (int, float)) else damage)
        block = int(c.get("block", 0) if isinstance(c.get("block"), (int, float)) else 0)
        upg_block = int(c.get("upgradedBlock", block) if isinstance(c.get("upgradedBlock"), (int, float)) else block)
        magic = int(c.get("magic", 0) if isinstance(c.get("magic"), (int, float)) else 0)
        upg_magic = int(c.get("upgradedMagic", magic) if isinstance(c.get("upgradedMagic"), (int, float)) else magic)
        replay = int(c.get("replay", 0) if isinstance(c.get("replay"), (int, float)) else 0)
        upg_replay = int(c.get("upgradedReplay", replay) if isinstance(c.get("upgradedReplay"), (int, float)) else replay)

        entry: Dict[str, Any] = {
            "id": cid,
            "cardClass": str(c.get("cardClass", "Colorless")).strip() or "Colorless",
            "name": sanitize_text(c.get("name", cid)),
            "type": str(c.get("type", "Skill")).strip(),
            "rarity": str(c.get("rarity", "Common")).strip(),
            "target": _normalize_card_target(str(c.get("target", "Self")).strip()),
            "cost": cost,
            "upgradedCost": upg_cost,
            "starCost": star_cost,
            "upgradedStarCost": upg_star_cost,
            "damage": damage,
            "upgradedDamage": upg_damage,
            "block": block,
            "upgradedBlock": upg_block,
            "magic": magic,
            "upgradedMagic": upg_magic,
            "exhaust": bool(c.get("exhaust", False)),
            "upgradedExhaust": bool(c.get("upgradedExhaust", c.get("exhaust", False))),
            "ethereal": bool(c.get("ethereal", False)),
            "upgradedEthereal": bool(c.get("upgradedEthereal", c.get("ethereal", False))),
            "innate": bool(c.get("innate", False)),
            "upgradedInnate": bool(c.get("upgradedInnate", c.get("innate", False))),
            "retain": bool(c.get("retain", False)),
            "upgradedRetain": bool(c.get("upgradedRetain", c.get("retain", False))),
            "xCost": bool(c.get("xCost", False)),
            "xStarCost": bool(c.get("xStarCost", False)),
            "sly": bool(c.get("sly", False)),
            "eternal": bool(c.get("eternal", False)),
            "shoot": bool(c.get("shoot", False)),
            "dislodge": bool(c.get("dislodge", False)),
            "replay": replay,
            "upgradedReplay": upg_replay,
            "noUpgrade": bool(c.get("noUpgrade", False)),
            "multiplayerOnly": bool(c.get("multiplayerOnly", False)),
            "hasBeta": bool(c.get("hasBeta", False)),
            "enchantmentDefault": str(c.get("enchantmentDefault", "")).strip(),
            "art": art,
            "desc": desc,
            "upgradedDesc": upg_desc,
        }
        effects = _convert_card_effects(entry, c.get("customEffects") or [])
        if effects:
            entry["effects"] = effects
        fix = BUILTIN_CARD_STAT_FIXUPS.get(cid)
        if fix:
            entry.update(fix)
        out.append(entry)

    official_count = len(out)
    required_legacy = {"zap", "dualcast", "strike_b", "defend_b", "strike_f", "defend_f", "foolish_shot", "ascenders_bane"}
    legacy_kept = 0
    for oc in old_cards:
        oid = str(oc.get("id", "")).strip()
        if not oid or oid in seen_ids:
            continue
        if oid not in quoted_refs and oid not in required_legacy:
            continue
        seen_ids.add(oid)
        art = str(oc.get("art", "art_strike")).strip()
        if art not in valid_arts:
            art = "art_strike"
        legacy_entry = {
            "id": oid,
            "cardClass": str(oc.get("cardClass", "Colorless")).strip() or "Colorless",
            "name": sanitize_text(oc.get("name", oid)),
            "type": str(oc.get("type", "Skill")).strip(),
            "rarity": "Special",
            "target": _normalize_card_target(str(oc.get("target", "Self")).strip()),
            "cost": int(oc.get("cost", 0)),
            "upgradedCost": int(oc.get("upgradedCost", oc.get("cost", 0))),
            "starCost": int(oc.get("starCost", 0)),
            "upgradedStarCost": int(oc.get("upgradedStarCost", oc.get("starCost", 0))),
            "damage": int(oc.get("damage", 0)),
            "upgradedDamage": int(oc.get("upgradedDamage", oc.get("damage", 0))),
            "block": int(oc.get("block", 0)),
            "upgradedBlock": int(oc.get("upgradedBlock", oc.get("block", 0))),
            "magic": int(oc.get("magic", 0)),
            "upgradedMagic": int(oc.get("upgradedMagic", oc.get("magic", 0))),
            "exhaust": bool(oc.get("exhaust", False)),
            "upgradedExhaust": bool(oc.get("upgradedExhaust", oc.get("exhaust", False))),
            "ethereal": bool(oc.get("ethereal", False)),
            "upgradedEthereal": bool(oc.get("upgradedEthereal", oc.get("ethereal", False))),
            "innate": bool(oc.get("innate", False)),
            "upgradedInnate": bool(oc.get("upgradedInnate", oc.get("innate", False))),
            "retain": bool(oc.get("retain", False)),
            "upgradedRetain": bool(oc.get("upgradedRetain", oc.get("retain", False))),
            "xCost": bool(oc.get("xCost", False)),
            "xStarCost": bool(oc.get("xStarCost", False)),
            "sly": bool(oc.get("sly", False)),
            "eternal": bool(oc.get("eternal", False)),
            "shoot": bool(oc.get("shoot", False)),
            "dislodge": bool(oc.get("dislodge", False)),
            "replay": int(oc.get("replay", 0)),
            "upgradedReplay": int(oc.get("upgradedReplay", 0)),
            "noUpgrade": bool(oc.get("noUpgrade", False)),
            "multiplayerOnly": bool(oc.get("multiplayerOnly", False)),
            "hasBeta": bool(oc.get("hasBeta", False)),
            "enchantmentDefault": str(oc.get("enchantmentDefault", "")).strip(),
            "art": art,
            "desc": sanitize_text(oc.get("desc", oid)),
            "upgradedDesc": sanitize_text(oc.get("upgradedDesc", oc.get("desc", oid))),
        }
        if oc.get("effects"):
            legacy_entry["effects"] = oc["effects"]
        out.append(legacy_entry)
        legacy_kept += 1

    # Sanity assertion on required IDs
    missing_req = required_legacy - seen_ids
    if missing_req:
        raise RuntimeError(f"Missing required card IDs: {sorted(missing_req)}")
    return out, official_count, legacy_kept


def _convert_relic_triggers(rid: str, raw_triggers: List[Dict[str, Any]]) -> List[Dict[str, Any]]:
    out: List[Dict[str, Any]] = []
    for t in raw_triggers:
        if not isinstance(t, dict):
            continue
        raw_hook = str(t.get("event", t.get("hook", ""))).strip()
        if raw_hook not in RELIC_HOOK_MAP:
            continue
        hook, default_turn = RELIC_HOOK_MAP[raw_hook]
        if (rid, hook) in HARDCODED_RELIC_HOOKS:
            continue
        raw_action = str(t.get("action", t.get("op", ""))).strip()
        if hook == "onObtain":
            op = RELIC_OBTAIN_OP_MAP.get(raw_action, "")
        elif hook == "onVictory":
            op = RELIC_VICTORY_OP_MAP.get(raw_action, "")
        else:
            op = RELIC_COMBAT_OP_MAP.get(raw_action, "")
        if not op:
            continue

        val_raw = t.get("value", 0)
        value = int(val_raw) if isinstance(val_raw, (int, float)) else 0
        # Skip zero-value no-op triggers for numeric ops
        if op in ("increase_max_hp", "gain_gold", "heal", "block", "draw", "gain_energy", "gain_stars", "summon_osty", "forge", "damage_all") and value == 0:
            continue

        param = ""
        if op.startswith("apply_power_") and t.get("power"):
            param = canonical_power_name(str(t["power"]))
            if not param:
                continue
        elif op == "channel_orb" and t.get("orbType"):
            param = str(t["orbType"]).strip().lower()
        elif op == "add_temp_card" and t.get("cardId"):
            param = str(t["cardId"]).strip()
        elif t.get("param"):
            param = str(t["param"]).strip()

        if op == "add_temp_card" and not param:
            continue

        spec: Dict[str, Any] = {"hook": hook, "op": op, "value": value}
        if param:
            spec["param"] = param
        tt = t.get("triggerTurn", t.get("turn", default_turn))
        if isinstance(tt, int) and tt > 0:
            spec["triggerTurn"] = tt
        out.append(spec)
    return out


def compile_relics(valid_icons: Set[str], quoted_refs: Set[str]) -> Tuple[List[Dict[str, Any]], int, int]:
    raw_relics = load_json(RESEARCH_DIR / "relics_sts2.json")
    old_relics = load_json(DATA_DIR / "relics.json")
    chars_data = load_json(RESEARCH_DIR / "characters_mechanics.json")
    ancients_data = load_json(RESEARCH_DIR / "ancients_sts2.json")

    # Map upgraded starter relic -> base starter relic
    upgraded_from_map: Dict[str, str] = {}
    for ch in chars_data.get("characters", []):
        base = (ch.get("starterRelic") or {}).get("id", "").strip().lower()
        upg = (ch.get("ancientStarterRelicUpgrade") or {}).get("id", "").strip().lower()
        if base and upg:
            upgraded_from_map[upg] = base

    # Collect singlePlayerOnly / multiplayerOnly flags from ancient boons
    sp_only_ids: Set[str] = set()
    mp_only_ids: Set[str] = set()
    for a in ancients_data:
        for b in a.get("boons", []):
            rid = str(b.get("relicId", "")).strip().lower()
            if not rid:
                continue
            if b.get("singlePlayerOnly"):
                sp_only_ids.add(rid)
            if b.get("multiplayerOnly"):
                mp_only_ids.add(rid)

    out: List[Dict[str, Any]] = []
    seen_ids: Set[str] = set()

    for r in raw_relics:
        rid = str(r["id"]).strip()
        seen_ids.add(rid)
        preferred_icon = f"relic_{rid}"
        icon = preferred_icon if preferred_icon in valid_icons else str(r.get("icon", "relic_vajra")).strip()
        if icon not in valid_icons:
            icon = "relic_vajra"
        entry: Dict[str, Any] = {
            "id": rid,
            "name": sanitize_text(r.get("name", rid)),
            "tier": str(r.get("tier", "Common")).strip(),
            "relicClass": str(r.get("relicClass", "All")).strip() or "All",
            "ancientUpgrade": bool(r.get("ancientUpgrade", False)),
            "upgradedFrom": upgraded_from_map.get(rid, ""),
            "multiplayerOnly": bool(r.get("multiplayerOnly", False)) or (rid in mp_only_ids),
            "singlePlayerOnly": bool(r.get("singlePlayerOnly", False)) or (rid in sp_only_ids),
            "icon": icon,
            "desc": sanitize_text(r.get("desc", "")),
        }
        triggers = _convert_relic_triggers(rid, r.get("triggers") or [])
        if triggers:
            entry["triggers"] = triggers
        out.append(entry)

    # Merge Fool starter relics song_bow & storyteller from characters_mechanics.json
    fool_entries = [
        {
            "id": "song_bow",
            "name": "歌曲之弓",
            "tier": "Starter",
            "relicClass": "Fool",
            "ancientUpgrade": False,
            "upgradedFrom": "",
            "multiplayerOnly": False,
            "singlePlayerOnly": False,
            "icon": "relic_song_bow" if "relic_song_bow" in valid_icons else ("relic_pen_nib" if "relic_pen_nib" in valid_icons else "relic_vajra"),
            "desc": "每场战斗开始时，获得 6 点瞄准。",
        },
        {
            "id": "storyteller",
            "name": "说书人",
            "tier": "Starter",
            "relicClass": "Fool",
            "ancientUpgrade": True,
            "upgradedFrom": "song_bow",
            "multiplayerOnly": False,
            "singlePlayerOnly": False,
            "icon": "relic_storyteller" if "relic_storyteller" in valid_icons else ("relic_fencing_manual" if "relic_fencing_manual" in valid_icons else "relic_vajra"),
            "desc": "每场战斗开始时，获得 12 点瞄准。每回合结束时，获得 3 点瞄准。",
        },
    ]
    for fe in fool_entries:
        if fe["id"] not in seen_ids:
            seen_ids.add(fe["id"])
            out.append(fe)

    official_count = len(out)  # 298 + 2 = 300

    # Retain legacy classic relics referenced in C++/tests as Special tier
    legacy_kept = 0
    for old_r in old_relics:
        oid = str(old_r.get("id", "")).strip()
        if not oid or oid in seen_ids:
            continue
        if oid not in quoted_refs and oid != "crown_of_stars":
            continue
        seen_ids.add(oid)
        icon = str(old_r.get("icon", "relic_vajra")).strip()
        if icon not in valid_icons:
            icon = "relic_vajra"
        out.append({
            "id": oid,
            "name": sanitize_text(old_r.get("name", oid)),
            "tier": "Special",
            "relicClass": str(old_r.get("relicClass", "All")).strip() or "All",
            "ancientUpgrade": False,
            "upgradedFrom": "",
            "multiplayerOnly": False,
            "singlePlayerOnly": False,
            "icon": icon,
            "desc": sanitize_text(old_r.get("desc", "")),
        })
        legacy_kept += 1

    return out, official_count, legacy_kept


def compile_potions(valid_icons: Set[str]) -> List[Dict[str, Any]]:
    raw_potions = load_json(RESEARCH_DIR / "potions_sts2.json")
    out: List[Dict[str, Any]] = []
    for p in raw_potions:
        icon = str(p.get("icon", "potion_fire")).strip()
        if icon not in valid_icons:
            icon = "potion_fire"
        target = str(p.get("target", "Self")).strip()
        if target not in ("None", "SingleEnemy", "AllEnemies", "Self", "SingleAlly", "AllAllies", "Passive"):
            target = "Self"
        effects: List[Dict[str, Any]] = []
        for ef in p.get("effects") or []:
            if not isinstance(ef, dict) or not ef.get("op"):
                continue
            val_raw = ef.get("value", ef.get("goldReward", ef.get("choices", 0)))
            val = int(val_raw) if isinstance(val_raw, (int, float)) else 0
            param = ""
            for pk in ("power", "orbType", "cardId", "cardType", "keyword", "mode", "cardColor", "target"):
                if ef.get(pk):
                    val_p = str(ef[pk]).strip()
                    param = canonical_power_name(val_p) if pk == "power" else val_p
                    break
            spec: Dict[str, Any] = {"op": str(ef["op"]).strip(), "value": val}
            if param:
                spec["param"] = param
            effects.append(spec)
        entry: Dict[str, Any] = {
            "id": str(p["id"]).strip(),
            "name": sanitize_text(p.get("name", p["id"])),
            "rarity": str(p.get("rarity", "Common")).strip(),
            "potionClass": str(p.get("potionClass", "All")).strip() or "All",
            "target": target,
            "icon": icon,
            "value": int(p.get("value", 0) if isinstance(p.get("value"), (int, float)) else 0),
            "desc": sanitize_text(p.get("desc", "")),
        }
        if effects:
            entry["effects"] = effects
        out.append(entry)
    return out


def _normalize_intent(raw_intent: str, move: Dict[str, Any]) -> str:
    if raw_intent in ALLOWED_INTENTS:
        return raw_intent
    if raw_intent == "AttackSummon":
        return "Summon" if move.get("summonId") else "AttackBuff"
    if raw_intent == "BuffDebuff":
        return "StrongDebuff"
    if raw_intent in ("Heal", "HealBuff"):
        return "Buff"
    return "Unknown"


def compile_monsters_and_encounters(
    valid_sprites: Set[str],
    builtin_ais: Set[str],
    quoted_refs: Set[str],
) -> Tuple[List[Dict[str, Any]], List[Dict[str, Any]], int, int]:
    am = load_json(RESEARCH_DIR / "acts_monsters_map.json")
    old_monsters = load_json(DATA_DIR / "monsters.json")

    monsters_out: List[Dict[str, Any]] = []
    seen_ids: Set[str] = set()

    for m in am.get("monsters", []):
        mid = str(m["id"]).strip()
        seen_ids.add(mid)
        sprite_candidates = [f"enemy_boss_{mid}", f"enemy_elite_{mid}", f"enemy_{mid}"]
        sprite = next((sc for sc in sprite_candidates if sc in valid_sprites), "")
        if not sprite:
            sprite = str(m.get("fallbackSprite", m.get("sprite", "enemy_slime"))).strip()
        if sprite not in valid_sprites:
            sprite = "enemy_slime"
        act_ids = [str(a).strip() for a in (m.get("actIds") or []) if str(a).strip()]
        act_num = ACT_ID_TO_NUM.get(act_ids[0], 1) if act_ids else 1

        min_hp = max(1, int(m.get("minHp", 20)))
        max_hp = max(min_hp, int(m.get("maxHp", min_hp)))
        asc_min = int(m.get("ascMinHp", 0) or 0)
        asc_max = int(m.get("ascMaxHp", 0) or 0)

        start_powers: List[Dict[str, Any]] = []
        for sp in m.get("startPowers") or []:
            if not isinstance(sp, dict) or not sp.get("power"):
                continue
            start_powers.append({
                "power": canonical_power_name(str(sp["power"])),
                "amount": int(sp.get("amount", 1) if isinstance(sp.get("amount"), (int, float)) else 1),
            })

        moves: List[Dict[str, Any]] = []
        summon_id_default = ""
        for idx, mv in enumerate(m.get("moves") or []):
            if not isinstance(mv, dict):
                continue
            intent = _normalize_intent(str(mv.get("intent", "Attack")).strip(), mv)
            damage = max(0, int(mv.get("damage", 0) if isinstance(mv.get("damage"), (int, float)) else 0))
            hits_raw = mv.get("hits", 1 if damage > 0 else 0)
            hits = max(0, int(hits_raw) if isinstance(hits_raw, (int, float)) else 0)
            block = max(0, int(mv.get("block", 0) if isinstance(mv.get("block"), (int, float)) else 0))
            debuff_power = canonical_power_name(str(mv.get("debuffPower", "") or ""))
            debuff_amount = int(mv.get("debuffAmount", 0) if isinstance(mv.get("debuffAmount"), (int, float)) else 0)
            buff_power = canonical_power_name(str(mv.get("buffPower", "") or ""))
            buff_amount = int(mv.get("buffAmount", 0) if isinstance(mv.get("buffAmount"), (int, float)) else 0)
            status_card_id = str(mv.get("statusCardId", "") or "").strip()
            status_count = max(0, int(mv.get("statusCount", 0) if isinstance(mv.get("statusCount"), (int, float)) else 0))
            weight = max(1, int(mv.get("weight", 100) if isinstance(mv.get("weight"), (int, float)) else 100))
            max_consec = max(1, int(mv.get("maxConsecutive", 2) if isinstance(mv.get("maxConsecutive"), (int, float)) else 2))
            heal_allies = max(0, int(mv.get("healAllies", 0) if isinstance(mv.get("healAllies"), (int, float)) else 0))
            summon_id = str(mv.get("summonId", "") or "").strip()
            if summon_id and not summon_id_default:
                summon_id_default = summon_id

            raw_mid = mv.get("moveId", idx + 1)
            move_id = int(raw_mid) if isinstance(raw_mid, int) and not isinstance(raw_mid, bool) else (idx + 1)

            mv_spec: Dict[str, Any] = {
                "moveId": move_id,
                "name": sanitize_text(mv.get("name", f"招式{idx + 1}")),
                "intent": intent,
                "damage": damage,
                "hits": hits,
                "block": block,
                "weight": weight,
                "maxConsecutive": max_consec,
            }
            if debuff_power and debuff_amount:
                mv_spec["debuffPower"] = debuff_power
                mv_spec["debuffAmount"] = debuff_amount
            if buff_power and buff_amount:
                mv_spec["buffPower"] = buff_power
                mv_spec["buffAmount"] = buff_amount
            if status_card_id and status_count:
                mv_spec["statusCardId"] = status_card_id
                mv_spec["statusCount"] = status_count
            if mv.get("buffAllMonsters"):
                mv_spec["buffAllMonsters"] = True
            if mv.get("blockAllMonsters"):
                mv_spec["blockAllMonsters"] = True
            if heal_allies:
                mv_spec["healAllies"] = heal_allies
            if summon_id:
                mv_spec["summonId"] = summon_id
                mv_spec["summonCount"] = max(1, int(mv.get("summonCount", 1) or 1))
            moves.append(mv_spec)

        entry: Dict[str, Any] = {
            "id": mid,
            "name": sanitize_text(m.get("name", mid)),
            "tier": str(m.get("tier", "Normal")).strip(),
            "minHp": min_hp,
            "maxHp": max_hp,
            "ascMinHp": asc_min,
            "ascMaxHp": asc_max,
            "sprite": sprite,
            "scale": float(m.get("scale", 1.0)),
            "act": act_num,
            "actIds": act_ids,
            "isMinion": bool(m.get("isMinion", False)),
            "isEventOnly": bool(m.get("isEventOnly", False)),
            "aiMode": "builtin" if mid in builtin_ais else "declarative",
        }
        if summon_id_default:
            entry["summonId"] = summon_id_default
        if m.get("tint"):
            entry["tint"] = m["tint"]
        if start_powers:
            entry["startPowers"] = start_powers
        if moves:
            entry["moves"] = moves
        monsters_out.append(entry)

    official_count = len(monsters_out)
    legacy_kept = 0
    for om in old_monsters:
        oid = str(om.get("id", "")).strip()
        if not oid or oid in seen_ids:
            continue
        if oid not in quoted_refs and oid not in builtin_ais:
            continue
        seen_ids.add(oid)
        sprite = str(om.get("sprite", "enemy_slime")).strip()
        if sprite not in valid_sprites:
            sprite = "enemy_slime"
        entry = {
            "id": oid,
            "name": sanitize_text(om.get("name", oid)),
            "tier": str(om.get("tier", "Normal")).strip(),
            "minHp": int(om.get("minHp", 20)),
            "maxHp": int(om.get("maxHp", 20)),
            "ascMinHp": int(om.get("ascMinHp", 0)),
            "ascMaxHp": int(om.get("ascMaxHp", 0)),
            "sprite": sprite,
            "scale": float(om.get("scale", 1.0)),
            "act": 0,
            "actIds": [],
            "isMinion": bool(om.get("isMinion", False)),
            "isEventOnly": True,
            "aiMode": "builtin",
        }
        if om.get("tint"):
            entry["tint"] = om["tint"]
        if om.get("startPowers"):
            entry["startPowers"] = om["startPowers"]
        if om.get("moves"):
            entry["moves"] = om["moves"]
        monsters_out.append(entry)
        legacy_kept += 1

    encounters_out: List[Dict[str, Any]] = []
    for e in am.get("encounters", []):
        eid = str(e.get("id", "")).strip()
        mons = [str(x).strip() for x in (e.get("monsters") or []) if str(x).strip()]
        if not eid or not mons:
            continue
        missing_mons = [x for x in mons if x not in seen_ids]
        if missing_mons:
            raise RuntimeError(f"Encounter '{eid}' references unknown monsters: {missing_mons}")
        encounters_out.append({
            "id": eid,
            "actId": str(e.get("actId", "overgrowth")).strip(),
            "pool": str(e.get("pool", "easy")).strip(),
            "weight": max(1, int(e.get("weight", 100))),
            "monsters": mons,
        })

    return monsters_out, encounters_out, official_count, legacy_kept


def compile_ancients(valid_event_imgs: Set[str]) -> Tuple[List[Dict[str, Any]], int]:
    raw_ancients = load_json(RESEARCH_DIR / "ancients_sts2.json")
    out: List[Dict[str, Any]] = []
    boon_total = 0
    for a in raw_ancients:
        aid = str(a["id"]).strip()
        preferred_img = f"ancient_{aid}"
        img = preferred_img if preferred_img in valid_event_imgs else str(a.get("fallbackImage", "event_neow")).strip()
        if img not in valid_event_imgs:
            img = "event_neow"
        boons: List[Dict[str, Any]] = []
        for b in a.get("boons") or []:
            label = sanitize_text(b.get("labelCn", b.get("label", b.get("enName", ""))))
            boons.append({
                "id": str(b.get("id", "")).strip(),
                "relicId": str(b.get("relicId", "")).strip(),
                "label": label,
                "effect": sanitize_text(b.get("effect", "")),
                "cost": sanitize_text(b.get("cost", "")),
                "multiplayerOnly": bool(b.get("multiplayerOnly", False)),
                "singlePlayerOnly": bool(b.get("singlePlayerOnly", False)),
            })
        boon_total += len(boons)
        out.append({
            "id": str(a["id"]).strip(),
            "enName": sanitize_text(a.get("enName", "")),
            "name": sanitize_text(a.get("name", a["id"])),
            "subtitle": sanitize_text(a.get("subtitle", "")),
            "quote": sanitize_text(a.get("quote", "")),
            "acts": [str(x).strip() for x in (a.get("acts") or []) if str(x).strip()],
            "fallbackImage": img,
            "boons": boons,
        })
    return out, boon_total


def compile_events(valid_event_imgs: Set[str], quoted_refs: Set[str]) -> Tuple[List[Dict[str, Any]], int, int]:
    raw_events = load_json(RESEARCH_DIR / "events_sts2.json")
    old_events = load_json(DATA_DIR / "events.json")

    out: List[Dict[str, Any]] = []
    seen_ids: Set[str] = set()

    for ev in raw_events:
        eid = str(ev["id"]).strip()
        seen_ids.add(eid)
        img = str(ev.get("fallbackImage", ev.get("image", "event_neow"))).strip()
        if img not in valid_event_imgs:
            img = "event_neow"
        act_ids = [str(a).strip() for a in (ev.get("actIds") or []) if str(a).strip()]
        act_nums = {ACT_ID_TO_NUM.get(a, 0) for a in act_ids} - {0}
        act_num = next(iter(act_nums)) if len(act_nums) == 1 else 0

        choices: List[Dict[str, Any]] = []
        for ch in ev.get("choices") or []:
            choices.append({
                "id": str(ch.get("id", "")).strip(),
                "label": sanitize_text(ch.get("label", "")),
                "effect": str(ch.get("effect", "leave")).strip() or "leave",
                "minGold": int(ch.get("minGold", 0) or 0),
            })

        out.append({
            "id": eid,
            "title": sanitize_text(ev.get("title", eid)),
            "body": sanitize_text(ev.get("body", "")),
            "image": img,
            "act": act_num,
            "actIds": act_ids,
            "choices": choices,
        })

    official_count = len(out)
    legacy_kept = 0
    for oev in old_events:
        oid = str(oev.get("id", "")).strip()
        if not oid or oid in seen_ids:
            continue
        if oid not in quoted_refs and oid != "neow":
            continue
        seen_ids.add(oid)
        img = str(oev.get("image", "event_neow")).strip()
        if img not in valid_event_imgs:
            img = "event_neow"
        out.append({
            "id": oid,
            "title": sanitize_text(oev.get("title", oid)),
            "body": sanitize_text(oev.get("body", "")),
            "image": img,
            "act": int(oev.get("act", 0) or 0),
            "actIds": [],
            "choices": [
                {
                    "id": str(ch.get("id", "")).strip(),
                    "label": sanitize_text(ch.get("label", "")),
                    "effect": str(ch.get("effect", "leave")).strip() or "leave",
                    "minGold": int(ch.get("minGold", 0) or 0),
                }
                for ch in (oev.get("choices") or [])
            ],
        })
        legacy_kept += 1

    if "neow" not in seen_ids:
        raise RuntimeError("Missing required legacy event 'neow'")
    return out, official_count, legacy_kept


def compile_achievements() -> List[Dict[str, Any]]:
    raw_achs = load_json(RESEARCH_DIR / "achievements_sts2.json")
    out: List[Dict[str, Any]] = []
    for a in raw_achs:
        out.append({
            "id": str(a["id"]).strip(),
            "enName": sanitize_text(a.get("enName", "")),
            "title": sanitize_text(a.get("title", a["id"])),
            "desc": sanitize_text(a.get("desc", "")),
            "category": str(a.get("category", "Combat")).strip() or "Combat",
            "triggerKey": str(a.get("triggerKey", "")).strip(),
            "targetValue": max(1, int(a.get("targetValue", 1) or 1)),
            "secret": bool(a.get("secret", False)),
        })
    return out


def main() -> int:
    valid_power_icons = scan_image_stems("powers")
    valid_card_arts = scan_image_stems("cards")
    valid_relic_icons = scan_image_stems("relics")
    valid_potion_icons = scan_image_stems("potions")
    valid_sprites = scan_image_stems("sprites")
    valid_event_imgs = scan_image_stems("events")

    builtin_ais = extract_builtin_monster_ais()
    quoted_refs = collect_referenced_legacy_ids()["quoted"]

    powers = compile_powers(valid_power_icons)
    cards, cards_official, cards_legacy = compile_cards(valid_card_arts, quoted_refs)
    relics, relics_official, relics_legacy = compile_relics(valid_relic_icons, quoted_refs)
    potions = compile_potions(valid_potion_icons)
    monsters, encounters, mons_official, mons_legacy = compile_monsters_and_encounters(
        valid_sprites, builtin_ais, quoted_refs
    )
    ancients, boon_total = compile_ancients(valid_event_imgs)
    events, events_official, events_legacy = compile_events(valid_event_imgs, quoted_refs)
    achievements = compile_achievements()

    write_json(DATA_DIR / "powers.json", powers)
    write_json(DATA_DIR / "cards.json", cards)
    write_json(DATA_DIR / "relics.json", relics)
    write_json(DATA_DIR / "potions.json", potions)
    write_json(DATA_DIR / "monsters.json", monsters)
    write_json(DATA_DIR / "encounters.json", encounters)
    write_json(DATA_DIR / "ancients.json", ancients)
    write_json(DATA_DIR / "events.json", events)
    write_json(DATA_DIR / "achievements.json", achievements)

    print("=== STS2 Data Compile Complete ===")
    print(f"  powers.json       : {len(powers)}")
    print(f"  cards.json        : {len(cards)} ({cards_official} STS2 + {cards_legacy} legacy Special)")
    print(f"  relics.json       : {len(relics)} ({relics_official} STS2 incl. Fool starters + {relics_legacy} legacy Special)")
    print(f"  potions.json      : {len(potions)}")
    print(f"  monsters.json     : {len(monsters)} ({mons_official} STS2 + {mons_legacy} legacy isEventOnly)")
    print(f"  encounters.json   : {len(encounters)}")
    print(f"  ancients.json     : {len(ancients)} ({boon_total} boons)")
    print(f"  events.json       : {len(events)} ({events_official} STS2 + {events_legacy} legacy)")
    print(f"  achievements.json : {len(achievements)}")

    # Final wiki-markup check across all generated JSONs
    wiki_pat = re.compile(r"\[\[|\]\]|\{\{|\}\}|<ref|File:|Category:|&nbsp;|'''")
    dirty = []
    for fname in (
        "powers.json", "cards.json", "relics.json", "potions.json",
        "monsters.json", "encounters.json", "ancients.json",
        "events.json", "achievements.json",
    ):
        txt = (DATA_DIR / fname).read_text(encoding="utf-8")
        if wiki_pat.search(txt):
            dirty.append(fname)
    if dirty:
        print(f"WARNING: leftover wiki markup detected in: {dirty}")
        return 1
    print("  wiki markup check : CLEAN")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
