#!/usr/bin/env python3
"""
Slay the Spire C++ — Graphical WebUI Developer Studio & Resource Validator.

Usage:
    python tools/dev_studio_web.py [--port 18765] [--no-browser]
    python tools/dev_studio_web.py --validate
    python tools/dev_studio_web.py --sync
"""

from __future__ import annotations

import argparse
import json
import mimetypes
import re
import shutil
import sys
import urllib.parse
import webbrowser
from http import HTTPStatus
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from typing import Any, Dict, List, Optional, Tuple

SCRIPT_DIR = Path(__file__).resolve().parent
PROJECT_ROOT = SCRIPT_DIR.parent
RESOURCES_DIR = PROJECT_ROOT / "Resources"
DATA_DIR = RESOURCES_DIR / "data"
MODS_DIR = RESOURCES_DIR / "mods"
IMAGES_DIR = RESOURCES_DIR / "images"
UI_HTML_PATH = SCRIPT_DIR / "dev_studio_ui" / "index.html"

SCHEMA: Dict[str, Any] = {
    "cardTypes": ["Attack", "Skill", "Power", "Status", "Curse"],
    "cardRarities": ["Basic", "Common", "Uncommon", "Rare", "Special", "Curse"],
    "cardTargets": ["None", "SingleEnemy", "AllEnemies", "Self", "SingleAlly", "AllAllies"],
    "cardClasses": ["Ironclad", "Silent", "Necrobinder", "Regent", "Colorless", "Status", "Curse"],
    "cardDests": ["Hand", "Discard", "DrawTop", "DrawRandom"],
    "cardOps": [
        "damage",
        "damage_all",
        "damage_random",
        "block",
        "draw",
        "gain_energy",
        "gain_stars",
        "apply_power_self",
        "apply_power_target",
        "apply_power_all",
        "heal",
        "summon_osty",
        "forge",
        "add_temp_card",
        "lose_hp",
        "discard_random",
        "exhaust_random",
        "upgrade_hand",
    ],
    "monsterTiers": ["Normal", "Elite", "Boss"],
    "aiModes": ["builtin", "cycle", "weighted"],
    "intents": [
        "Attack",
        "AttackDefend",
        "AttackDebuff",
        "AttackBuff",
        "Defend",
        "DefendBuff",
        "Buff",
        "Debuff",
        "StrongDebuff",
        "Sleep",
        "Escape",
        "Unknown",
    ],
    "relicTiers": ["Starter", "Common", "Uncommon", "Rare", "Shop", "Boss", "Special"],
    "relicClasses": ["All", "Ironclad", "Silent", "Necrobinder", "Regent"],
    "relicHooks": ["onObtain", "onCombatStart", "onTurnStart", "onTurnEnd", "onVictory"],
    "relicObtainOps": ["increase_max_hp", "gain_gold", "heal"],
    "relicVictoryOps": ["heal"],
    "relicCombatOps": [
        "block",
        "draw",
        "gain_energy",
        "gain_stars",
        "heal",
        "summon_osty",
        "forge",
        "apply_power_self",
        "apply_power_all",
        "damage_all",
        "add_temp_card",
    ],
    "powers": [
        "Strength",
        "Dexterity",
        "Vulnerable",
        "Weak",
        "Frail",
        "Ritual",
        "Enrage",
        "Metallicize",
        "Barricade",
        "DemonForm",
        "SharpHide",
        "CurlUp",
        "Artifact",
        "FlameBarrier",
        "FeelNoPain",
        "Combust",
        "DarkEmbrace",
        "LoseStrengthEot",
        "NoDraw",
        "SporeCloud",
        "ModeShift",
        "Sleeping",
        "Poison",
        "Accuracy",
        "NoxiousFumes",
        "InfiniteBlades",
        "Blur",
        "NextTurnBlock",
        "NextTurnEnergy",
        "NextTurnDraw",
        "AfterImage",
        "ThousandCuts",
        "Envenom",
        "GainStrengthEot",
        "Doom",
        "Thorns",
        "Plow",
        "Ringing",
        "SteamEruption",
        "Reanimate",
        "ChildOfStars",
        "SeekingEdge",
        "Haunt",
        "LichForm",
        "Furnace",
        "Genesis",
        "NextTurnStars",
        "SadisticNature",
        "StarEmperor",
        "Tank",
        "BeaconOfHope",
        "Flanking",
        "PlatedArmor",
        "Curiosity",
        "TimeWarp",
        "Unawakened",
        "Fading",
        "Explosive",
        "Hex",
        "Intangible",
    ],
}

SAFE_ID_RE = re.compile(r"^[A-Za-z0-9_.\-]+$")


def load_data_list(path: Path) -> List[Dict[str, Any]]:
    if not path.exists():
        return []
    with path.open("r", encoding="utf-8") as f:
        data = json.load(f)
    if isinstance(data, list):
        return data
    if isinstance(data, dict):
        for key in ("cards", "monsters", "relics", "events"):
            if isinstance(data.get(key), list):
                return data[key]
    return []


def save_data_list(path: Path, items: List[Dict[str, Any]]) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    tmp = path.with_suffix(path.suffix + ".tmp")
    with tmp.open("w", encoding="utf-8", newline="\n") as f:
        json.dump(items, f, ensure_ascii=False, indent=2)
        f.write("\n")
    tmp.replace(path)


def load_json_obj(path: Path, default: Dict[str, Any]) -> Dict[str, Any]:
    if not path.exists():
        return dict(default)
    with path.open("r", encoding="utf-8") as f:
        data = json.load(f)
    return data if isinstance(data, dict) else dict(default)


def save_json_obj(path: Path, data: Dict[str, Any]) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    tmp = path.with_suffix(path.suffix + ".tmp")
    with tmp.open("w", encoding="utf-8", newline="\n") as f:
        json.dump(data, f, ensure_ascii=False, indent=2)
        f.write("\n")
    tmp.replace(path)


def list_assets() -> Dict[str, List[str]]:
    def scan_stems(sub: str, prefix_filter: Optional[str] = None) -> List[str]:
        folder = IMAGES_DIR / sub
        if not folder.exists():
            return []
        stems: List[str] = []
        for p in sorted(folder.iterdir()):
            if p.is_file() and p.suffix.lower() == ".png":
                if prefix_filter and not p.name.startswith(prefix_filter):
                    continue
                stems.append(p.stem)
        return stems

    return {
        "cardArts": scan_stems("cards", "art_"),
        "cardFrames": scan_stems("cards", "card_frame_"),
        "monsterSprites": scan_stems("sprites"),
        "relicIcons": scan_stems("relics"),
        "eventImages": scan_stems("events"),
    }


def list_mod_files() -> List[Dict[str, Any]]:
    MODS_DIR.mkdir(parents=True, exist_ok=True)
    mods: List[Dict[str, Any]] = []
    for p in sorted(MODS_DIR.iterdir()):
        if not p.is_file():
            continue
        name = p.name
        if name.endswith(".json"):
            status = "active"
        elif name.endswith(".json.disabled"):
            status = "disabled"
        elif name.endswith(".json.sample"):
            status = "sample"
        else:
            continue
        entry: Dict[str, Any] = {
            "filename": name,
            "status": status,
            "active": status == "active",
            "cardsCount": 0,
            "monstersCount": 0,
            "relicsCount": 0,
            "parseError": None,
        }
        try:
            doc = load_json_obj(p, {})
            entry["modName"] = doc.get("modName", p.stem)
            entry["cardsCount"] = len(doc.get("cards", []))
            entry["monstersCount"] = len(doc.get("monsters", []))
            entry["relicsCount"] = len(doc.get("relics", []))
            entry["data"] = doc
        except Exception as exc:
            entry["parseError"] = str(exc)
        mods.append(entry)
    return mods


def resolve_asset_file(subdir: str, key: str) -> Optional[Path]:
    if not key:
        return None
    norm = key.replace("\\", "/").lstrip("/")
    if "/" in norm:
        if norm.startswith("Resources/"):
            norm = norm[len("Resources/") :]
        candidate = (RESOURCES_DIR / norm).resolve()
    else:
        fname = norm if norm.lower().endswith(".png") else f"{norm}.png"
        candidate = (IMAGES_DIR / subdir / fname).resolve()
    try:
        candidate.relative_to(RESOURCES_DIR.resolve())
    except ValueError:
        return None
    return candidate


def validate_card_entry(card: Dict[str, Any], source: str, errors: List[str], warnings: List[str]) -> None:
    cid = str(card.get("id", "")).strip()
    if not cid:
        errors.append(f"[{source}] Card missing 'id'")
        return
    if not SAFE_ID_RE.match(cid):
        errors.append(f"[{source}] Card '{cid}' contains invalid id characters")
    for req in ("name", "type", "rarity", "target", "desc"):
        if not str(card.get(req, "")).strip():
            errors.append(f"[{source}] Card '{cid}' missing required field '{req}'")
    if "cost" not in card or not isinstance(card.get("cost"), int):
        errors.append(f"[{source}] Card '{cid}' missing integer 'cost'")
    if card.get("type") not in SCHEMA["cardTypes"]:
        errors.append(f"[{source}] Card '{cid}' invalid type: {card.get('type')}")
    if card.get("rarity") not in SCHEMA["cardRarities"]:
        errors.append(f"[{source}] Card '{cid}' invalid rarity: {card.get('rarity')}")
    if card.get("target") not in SCHEMA["cardTargets"]:
        errors.append(f"[{source}] Card '{cid}' invalid target: {card.get('target')}")
    ccls = card.get("cardClass", "Ironclad")
    if ccls not in SCHEMA["cardClasses"]:
        errors.append(f"[{source}] Card '{cid}' invalid cardClass: {ccls}")
    art = str(card.get("art", "")).strip()
    if art:
        p = resolve_asset_file("cards", art)
        if not p or not p.exists():
            errors.append(f"[{source}] Card '{cid}' missing art file: {art}")
    effects = card.get("effects", [])
    if effects is not None:
        if not isinstance(effects, list):
            errors.append(f"[{source}] Card '{cid}' 'effects' must be an array")
        else:
            for idx, eff in enumerate(effects):
                op = eff.get("op", "")
                if op not in SCHEMA["cardOps"]:
                    errors.append(f"[{source}] Card '{cid}' effect[{idx}] invalid op '{op}'")
                if op.startswith("apply_power_") and eff.get("param") not in SCHEMA["powers"]:
                    errors.append(
                        f"[{source}] Card '{cid}' effect[{idx}] unknown PowerId '{eff.get('param')}'"
                    )
                dest = eff.get("dest", "Discard")
                if dest and dest not in SCHEMA["cardDests"]:
                    errors.append(f"[{source}] Card '{cid}' effect[{idx}] invalid dest '{dest}'")


def validate_monster_entry(
    mon: Dict[str, Any], source: str, errors: List[str], warnings: List[str]
) -> None:
    mid = str(mon.get("id", "")).strip()
    if not mid:
        errors.append(f"[{source}] Monster missing 'id'")
        return
    if not SAFE_ID_RE.match(mid):
        errors.append(f"[{source}] Monster '{mid}' contains invalid id characters")
    for req in ("name", "tier", "sprite"):
        if not str(mon.get(req, "")).strip():
            errors.append(f"[{source}] Monster '{mid}' missing required field '{req}'")
    if mon.get("tier") not in SCHEMA["monsterTiers"]:
        errors.append(f"[{source}] Monster '{mid}' invalid tier: {mon.get('tier')}")
    min_hp = mon.get("minHp")
    max_hp = mon.get("maxHp")
    if not isinstance(min_hp, int) or not isinstance(max_hp, int) or min_hp <= 0 or max_hp < min_hp:
        errors.append(f"[{source}] Monster '{mid}' invalid minHp/maxHp: {min_hp}/{max_hp}")
    scale = mon.get("scale", 1.0)
    if not isinstance(scale, (int, float)) or scale <= 0:
        errors.append(f"[{source}] Monster '{mid}' invalid positive scale: {scale}")
    sprite = str(mon.get("sprite", "")).strip()
    if sprite:
        p = resolve_asset_file("sprites", sprite)
        if not p or not p.exists():
            errors.append(f"[{source}] Monster '{mid}' missing sprite file: {sprite}")
    act = mon.get("act", 1)
    if act not in (1, 2, 3):
        errors.append(f"[{source}] Monster '{mid}' invalid act '{act}' (expected 1..3)")
    tint = mon.get("tint")
    if tint is not None:
        if (
            not isinstance(tint, list)
            or len(tint) != 3
            or any(not isinstance(c, int) or c < 0 or c > 255 for c in tint)
        ):
            errors.append(f"[{source}] Monster '{mid}' invalid tint RGB array: {tint}")
    ai_mode = mon.get("aiMode", "builtin")
    if ai_mode not in SCHEMA["aiModes"]:
        errors.append(f"[{source}] Monster '{mid}' invalid aiMode: {ai_mode}")
    for sp in mon.get("startPowers", []):
        if sp.get("power") not in SCHEMA["powers"]:
            errors.append(f"[{source}] Monster '{mid}' unknown startPower: {sp.get('power')}")
    moves = mon.get("moves", [])
    if ai_mode in ("cycle", "weighted") and not moves:
        errors.append(f"[{source}] Monster '{mid}' uses aiMode='{ai_mode}' with empty moves[]")
    for idx, mv in enumerate(moves):
        if "moveId" in mv and not isinstance(mv.get("moveId"), int):
            errors.append(f"[{source}] Monster '{mid}' move[{idx}] moveId must be integer")
        if mv.get("intent") not in SCHEMA["intents"]:
            errors.append(f"[{source}] Monster '{mid}' move[{idx}] invalid intent '{mv.get('intent')}'")
        for pkey in ("debuffPower", "buffPower"):
            pval = str(mv.get(pkey, "")).strip()
            if pval and pval not in SCHEMA["powers"]:
                errors.append(f"[{source}] Monster '{mid}' move[{idx}] invalid {pkey} '{pval}'")


def validate_relic_entry(
    rel: Dict[str, Any], source: str, errors: List[str], warnings: List[str]
) -> None:
    rid = str(rel.get("id", "")).strip()
    if not rid:
        errors.append(f"[{source}] Relic missing 'id'")
        return
    if not SAFE_ID_RE.match(rid):
        errors.append(f"[{source}] Relic '{rid}' contains invalid id characters")
    for req in ("name", "tier", "icon", "desc"):
        if not str(rel.get(req, "")).strip():
            errors.append(f"[{source}] Relic '{rid}' missing required field '{req}'")
    if rel.get("tier") not in SCHEMA["relicTiers"]:
        errors.append(f"[{source}] Relic '{rid}' invalid tier: {rel.get('tier')}")
    rcls = rel.get("relicClass", "All")
    if rcls not in SCHEMA["relicClasses"]:
        errors.append(f"[{source}] Relic '{rid}' invalid relicClass: {rcls}")
    icon = str(rel.get("icon", "")).strip()
    if icon:
        p = resolve_asset_file("relics", icon)
        if not p or not p.exists():
            errors.append(f"[{source}] Relic '{rid}' missing icon file: {icon}")
    for idx, tr in enumerate(rel.get("triggers", [])):
        hook = tr.get("hook", "")
        op = tr.get("op", "")
        if hook not in SCHEMA["relicHooks"]:
            errors.append(f"[{source}] Relic '{rid}' trigger[{idx}] invalid hook '{hook}'")
            continue
        if hook == "onObtain" and op not in SCHEMA["relicObtainOps"]:
            errors.append(f"[{source}] Relic '{rid}' trigger[{idx}] invalid onObtain op '{op}'")
        elif hook == "onVictory" and op not in SCHEMA["relicVictoryOps"]:
            errors.append(f"[{source}] Relic '{rid}' trigger[{idx}] invalid onVictory op '{op}'")
        elif hook in ("onCombatStart", "onTurnStart", "onTurnEnd") and op not in SCHEMA["relicCombatOps"]:
            errors.append(f"[{source}] Relic '{rid}' trigger[{idx}] invalid combat op '{op}'")
        if op.startswith("apply_power_") and tr.get("param") not in SCHEMA["powers"]:
            errors.append(
                f"[{source}] Relic '{rid}' trigger[{idx}] invalid PowerId '{tr.get('param')}'"
            )


def validate_all() -> Dict[str, Any]:
    errors: List[str] = []
    warnings: List[str] = []

    cards = load_data_list(DATA_DIR / "cards.json")
    monsters = load_data_list(DATA_DIR / "monsters.json")
    relics = load_data_list(DATA_DIR / "relics.json")
    events = load_data_list(DATA_DIR / "events.json")

    def check_dup_ids(items: List[Dict[str, Any]], label: str) -> None:
        seen = set()
        for item in items:
            iid = str(item.get("id", "")).strip()
            if not iid:
                continue
            if iid in seen:
                errors.append(f"[data/{label}.json] Duplicate id: {iid}")
            seen.add(iid)

    check_dup_ids(cards, "cards")
    check_dup_ids(monsters, "monsters")
    check_dup_ids(relics, "relics")
    check_dup_ids(events, "events")

    for c in cards:
        validate_card_entry(c, "data/cards.json", errors, warnings)
    for m in monsters:
        validate_monster_entry(m, "data/monsters.json", errors, warnings)
    for r in relics:
        validate_relic_entry(r, "data/relics.json", errors, warnings)
    for e in events:
        eid = str(e.get("id", "")).strip()
        if not eid or not str(e.get("title", "")).strip():
            errors.append(f"[data/events.json] Event missing id/title: {eid}")
        img = str(e.get("image", "")).strip()
        if img:
            p = resolve_asset_file("events", img)
            if not p or not p.exists():
                errors.append(f"[data/events.json] Event '{eid}' missing image: {img}")

    active_mods = 0
    for mod in list_mod_files():
        if mod["parseError"]:
            errors.append(f"[mods/{mod['filename']}] JSON parse error: {mod['parseError']}")
            continue
        if not mod["active"]:
            continue
        active_mods += 1
        doc = mod.get("data", {})
        src = f"mods/{mod['filename']}"
        for c in doc.get("cards", []):
            validate_card_entry(c, src, errors, warnings)
        for m in doc.get("monsters", []):
            validate_monster_entry(m, src, errors, warnings)
        for r in doc.get("relics", []):
            validate_relic_entry(r, src, errors, warnings)

    return {
        "ok": len(errors) == 0,
        "errors": errors,
        "warnings": warnings,
        "stats": {
            "cards": len(cards),
            "monsters": len(monsters),
            "relics": len(relics),
            "events": len(events),
            "activeMods": active_mods,
        },
    }


def find_runtime_resource_dirs() -> List[Path]:
    targets: List[Path] = []
    for cfg in ("Release", "Debug", "RelWithDebInfo"):
        candidate = PROJECT_ROOT / "build-win32" / "bin" / "SlayTheSpireCpp" / cfg / "Resources"
        if candidate.exists():
            targets.append(candidate)
    return targets


def sync_runtime_resources() -> Dict[str, Any]:
    targets = find_runtime_resource_dirs()
    synced_files = 0
    synced_dirs: List[str] = []
    for res_target in targets:
        dst_data = res_target / "data"
        dst_mods = res_target / "mods"
        dst_data.mkdir(parents=True, exist_ok=True)
        dst_mods.mkdir(parents=True, exist_ok=True)
        for src in DATA_DIR.glob("*.json"):
            shutil.copy2(src, dst_data / src.name)
            synced_files += 1
        for old in dst_mods.iterdir():
            if old.is_file() and (
                old.name.endswith(".json")
                or old.name.endswith(".json.disabled")
                or old.name.endswith(".json.sample")
            ):
                old.unlink()
        if MODS_DIR.exists():
            for src in MODS_DIR.iterdir():
                if src.is_file():
                    shutil.copy2(src, dst_mods / src.name)
                    synced_files += 1
        synced_dirs.append(str(res_target))
    return {
        "ok": True,
        "syncedDirs": synced_dirs,
        "syncedFiles": synced_files,
        "message": (
            "已同步到运行目录，请回到游戏内按 F5（或打开暂停菜单点击热重载）立即生效。"
            if synced_dirs
            else "源 Resources 已更新（未检测到已构建的 build-win32 运行副本，构建时将自动拷贝）。"
        ),
    }


def build_state_payload() -> Dict[str, Any]:
    cards = load_data_list(DATA_DIR / "cards.json")
    monsters = load_data_list(DATA_DIR / "monsters.json")
    relics = load_data_list(DATA_DIR / "relics.json")
    events = load_data_list(DATA_DIR / "events.json")
    mods = []
    for m in list_mod_files():
        clean = {k: v for k, v in m.items() if k != "data"}
        mods.append(clean)
    return {
        "schema": SCHEMA,
        "assets": list_assets(),
        "cards": cards,
        "monsters": monsters,
        "relics": relics,
        "events": events,
        "mods": mods,
        "runtimeTargets": [str(p) for p in find_runtime_resource_dirs()],
    }


def upsert_item(filename: str, item: Dict[str, Any]) -> Tuple[bool, str]:
    iid = str(item.get("id", "")).strip()
    if not iid or not SAFE_ID_RE.match(iid):
        return False, "Missing or invalid 'id' (allowed: letters, digits, _, -, .)"
    path = DATA_DIR / filename
    items = load_data_list(path)
    replaced = False
    for idx, existing in enumerate(items):
        if existing.get("id") == iid:
            items[idx] = item
            replaced = True
            break
    if not replaced:
        items.append(item)
    save_data_list(path, items)
    sync_runtime_resources()
    return True, ("updated" if replaced else "created")


def delete_item(filename: str, item_id: str) -> Tuple[bool, str]:
    path = DATA_DIR / filename
    items = load_data_list(path)
    new_items = [x for x in items if x.get("id") != item_id]
    if len(new_items) == len(items):
        return False, f"ID '{item_id}' not found"
    save_data_list(path, new_items)
    sync_runtime_resources()
    return True, "deleted"


class DevStudioHandler(BaseHTTPRequestHandler):
    server_version = "SpireDevStudio/1.1"

    def log_message(self, format: str, *args: Any) -> None:  # noqa: A002
        pass

    def _send_json(self, payload: Any, status: int = 200) -> None:
        raw = json.dumps(payload, ensure_ascii=False).encode("utf-8")
        self.send_response(status)
        self.send_header("Content-Type", "application/json; charset=utf-8")
        self.send_header("Content-Length", str(len(raw)))
        self.send_header("Cache-Control", "no-store")
        self.end_headers()
        self.wfile.write(raw)

    def _read_json_body(self) -> Dict[str, Any]:
        length = int(self.headers.get("Content-Length", "0"))
        if length <= 0:
            return {}
        raw = self.rfile.read(length)
        return json.loads(raw.decode("utf-8"))

    def do_GET(self) -> None:
        parsed = urllib.parse.urlparse(self.path)
        path = parsed.path

        if path in ("/", "/index.html"):
            if not UI_HTML_PATH.exists():
                self.send_error(HTTPStatus.NOT_FOUND, "index.html missing")
                return
            data = UI_HTML_PATH.read_bytes()
            self.send_response(HTTPStatus.OK)
            self.send_header("Content-Type", "text/html; charset=utf-8")
            self.send_header("Content-Length", str(len(data)))
            self.end_headers()
            self.wfile.write(data)
            return

        if path == "/api/state":
            self._send_json(build_state_payload())
            return

        if path == "/api/validate":
            self._send_json(validate_all())
            return

        if path.startswith("/images/"):
            rel = urllib.parse.unquote(path[len("/images/") :])
            target = (IMAGES_DIR / rel).resolve()
            try:
                target.relative_to(IMAGES_DIR.resolve())
            except ValueError:
                self.send_error(HTTPStatus.FORBIDDEN, "Invalid path")
                return
            if not target.is_file():
                self.send_error(HTTPStatus.NOT_FOUND, "Image not found")
                return
            mime, _ = mimetypes.guess_type(str(target))
            data = target.read_bytes()
            self.send_response(HTTPStatus.OK)
            self.send_header("Content-Type", mime or "application/octet-stream")
            self.send_header("Content-Length", str(len(data)))
            self.send_header("Cache-Control", "max-age=300")
            self.end_headers()
            self.wfile.write(data)
            return

        self.send_error(HTTPStatus.NOT_FOUND, "Endpoint not found")

    def _handle_upsert(self, filename: str, validator: Any) -> None:
        try:
            body = self._read_json_body()
        except Exception as exc:
            self._send_json({"ok": False, "error": f"Invalid JSON: {exc}"}, 400)
            return
        errs: List[str] = []
        warns: List[str] = []
        validator(body, f"data/{filename}", errs, warns)
        if errs:
            self._send_json({"ok": False, "errors": errs}, 400)
            return
        ok, action = upsert_item(filename, body)
        if not ok:
            self._send_json({"ok": False, "error": action}, 400)
            return
        self._send_json({"ok": True, "action": action, "id": body.get("id")})

    def do_POST(self) -> None:
        parsed = urllib.parse.urlparse(self.path)
        path = parsed.path

        if path == "/api/cards":
            self._handle_upsert("cards.json", validate_card_entry)
            return
        if path == "/api/monsters":
            self._handle_upsert("monsters.json", validate_monster_entry)
            return
        if path == "/api/relics":
            self._handle_upsert("relics.json", validate_relic_entry)
            return
        if path == "/api/validate":
            self._send_json(validate_all())
            return
        if path == "/api/sync":
            self._send_json(sync_runtime_resources())
            return

        if path == "/api/mods/export":
            try:
                body = self._read_json_body()
            except Exception as exc:
                self._send_json({"ok": False, "error": f"Invalid JSON: {exc}"}, 400)
                return
            raw_name = str(body.get("filename", "custom_pack")).strip()
            stem = re.sub(r"[^A-Za-z0-9_\-]", "_", raw_name.replace(".json", ""))
            if not stem:
                self._send_json({"ok": False, "error": "Invalid mod filename"}, 400)
                return
            enable = bool(body.get("enable", True))
            ext = ".json" if enable else ".json.disabled"
            out_path = MODS_DIR / f"{stem}{ext}"
            pack: Dict[str, Any] = {"modName": stem}
            has_items = False
            for k in ("cards", "monsters", "relics"):
                arr = body.get(k)
                if isinstance(arr, list) and arr:
                    pack[k] = arr
                    has_items = True
            if not has_items:
                self._send_json({"ok": False, "error": "Mod pack has no cards/monsters/relics"}, 400)
                return
            errs: List[str] = []
            warns: List[str] = []
            for c in pack.get("cards", []):
                validate_card_entry(c, out_path.name, errs, warns)
            for m in pack.get("monsters", []):
                validate_monster_entry(m, out_path.name, errs, warns)
            for r in pack.get("relics", []):
                validate_relic_entry(r, out_path.name, errs, warns)
            if errs:
                self._send_json({"ok": False, "errors": errs}, 400)
                return
            save_json_obj(out_path, pack)
            sync_runtime_resources()
            self._send_json({"ok": True, "filename": out_path.name})
            return

        if path == "/api/mods/toggle":
            try:
                body = self._read_json_body()
            except Exception as exc:
                self._send_json({"ok": False, "error": f"Invalid JSON: {exc}"}, 400)
                return
            fname = Path(str(body.get("filename", ""))).name
            enable = bool(body.get("enable", True))
            src = (MODS_DIR / fname).resolve()
            try:
                src.relative_to(MODS_DIR.resolve())
            except ValueError:
                self._send_json({"ok": False, "error": "Forbidden mod path"}, 403)
                return
            if not src.is_file():
                self._send_json({"ok": False, "error": f"Mod file not found: {fname}"}, 404)
                return
            if fname.endswith(".json.sample"):
                target_name = fname[: -len(".sample")]
                dst = MODS_DIR / target_name
                shutil.copy2(src, dst)
            elif fname.endswith(".json.disabled") and enable:
                dst = MODS_DIR / fname[: -len(".disabled")]
                src.rename(dst)
            elif fname.endswith(".json") and not enable:
                dst = MODS_DIR / (fname + ".disabled")
                src.rename(dst)
            else:
                dst = src
            sync_runtime_resources()
            self._send_json({"ok": True, "filename": dst.name})
            return

        self.send_error(HTTPStatus.NOT_FOUND, "Endpoint not found")

    def do_PUT(self) -> None:
        self.do_POST()

    def do_DELETE(self) -> None:
        parsed = urllib.parse.urlparse(self.path)
        path = parsed.path
        if path.startswith("/api/cards/"):
            iid = urllib.parse.unquote(path[len("/api/cards/") :])
            ok, msg = delete_item("cards.json", iid)
            self._send_json({"ok": ok, "message": msg}, 200 if ok else 404)
            return
        if path.startswith("/api/monsters/"):
            iid = urllib.parse.unquote(path[len("/api/monsters/") :])
            ok, msg = delete_item("monsters.json", iid)
            self._send_json({"ok": ok, "message": msg}, 200 if ok else 404)
            return
        if path.startswith("/api/relics/"):
            iid = urllib.parse.unquote(path[len("/api/relics/") :])
            ok, msg = delete_item("relics.json", iid)
            self._send_json({"ok": ok, "message": msg}, 200 if ok else 404)
            return
        self.send_error(HTTPStatus.NOT_FOUND, "Endpoint not found")


def main() -> int:
    parser = argparse.ArgumentParser(description="Slay the Spire C++ Graphical Developer Studio")
    parser.add_argument("--host", default="127.0.0.1", help="Bind host (default 127.0.0.1)")
    parser.add_argument("--port", type=int, default=18765, help="HTTP port (default 18765)")
    parser.add_argument("--no-browser", action="store_true", help="Do not auto-open browser")
    parser.add_argument("--validate", action="store_true", help="Validate JSON configs & mods and exit")
    parser.add_argument("--sync", action="store_true", help="Sync Resources/data & mods to build runtime dirs")
    args = parser.parse_args()

    if args.validate:
        res = validate_all()
        st = res["stats"]
        print(
            f"VALIDATION ok={res['ok']} cards={st['cards']} monsters={st['monsters']} "
            f"relics={st['relics']} events={st['events']} activeMods={st['activeMods']}"
        )
        for err in res["errors"]:
            print(f"  ERROR: {err}", file=sys.stderr)
        for warn in res["warnings"]:
            print(f"  WARN: {warn}")
        return 0 if res["ok"] else 1

    if args.sync:
        res = sync_runtime_resources()
        print(json.dumps(res, ensure_ascii=False, indent=2))
        return 0

    server = ThreadingHTTPServer((args.host, args.port), DevStudioHandler)
    url = f"http://{args.host}:{args.port}/"
    print(f"Slay the Spire C++ Developer Studio running at {url}")
    print("Press Ctrl+C to stop.")
    if not args.no_browser:
        webbrowser.open(url)
    try:
        server.serve_forever()
    except KeyboardInterrupt:
        print("\nShutting down Developer Studio.")
        server.server_close()
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
