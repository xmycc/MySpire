import argparse
import json
import math
import os
import shutil
from collections import deque
from pathlib import Path
from typing import Dict, List, Optional, Tuple

import numpy as np
from PIL import Image, ImageDraw, ImageFilter, ImageEnhance, ImageOps


ROOT = Path(r"e:\testspire2")
RES_IMAGES = ROOT / "Resources" / "images"
RES_DATA = ROOT / "Resources" / "data"
BACKUP_IMAGES = ROOT / "build-win32" / "images_backup_before_remaster"
RAW_ROOT = ROOT / "build-win32" / "remaster_raw"
REFS_DIR = RAW_ROOT / "refs"
RAW_DIR = RAW_ROOT / "raw"
QA_DIR = RAW_ROOT / "qa"
MANIFEST_PATH = RAW_ROOT / "manifest.json"
STYLE_ANCHOR_SRC = Path(
    r"C:\Users\XMY\.gemini\antigravity\brain\a09e3d22-7d29-45b0-8edf-34da117c72d2\style_anchor_bg_title_1796803538374.jpg"
)

CARD_ALIASES = {
    "art_strike": "art_strike_r",
    "art_defend": "art_defend_r",
    "art_flame": "art_flame_barrier",
    "art_armor": "art_ghostly_armor",
    "art_blood": "art_offering",
    "art_cloak": "art_cloak_and_dagger",
    "art_curse": "art_injury",
    "art_dagger": "art_shiv",
    "art_flask": "art_bouncing_flask",
    "art_poison": "art_deadly_poison",
    "art_status": "art_wound",
}

SPRITE_ALIASES = {
    "enemy_louse": "enemy_red_louse",
    "enemy_slime": "enemy_acid_slime_m",
}

MAP_ALIASES = {
    "map_boss": "map_boss_slime",
}


def ensure_dirs() -> None:
    for d in (REFS_DIR, RAW_DIR, QA_DIR):
        d.mkdir(parents=True, exist_ok=True)


def cmd_backup() -> None:
    if BACKUP_IMAGES.exists():
        print(f"[backup] Existing backup kept at {BACKUP_IMAGES}")
        return
    shutil.copytree(RES_IMAGES, BACKUP_IMAGES)
    print(f"[backup] Backed up {RES_IMAGES} -> {BACKUP_IMAGES}")


def fit_cover(img: Image.Image, target_w: int, target_h: int) -> Image.Image:
    src = img.convert("RGBA")
    sw, sh = src.size
    scale = max(target_w / sw, target_h / sh)
    nw, nh = int(round(sw * scale)), int(round(sh * scale))
    resized = src.resize((nw, nh), Image.Resampling.LANCZOS)
    left = (nw - target_w) // 2
    top = (nh - target_h) // 2
    return resized.crop((left, top, left + target_w, top + target_h))


def fit_contain_rgba(img: Image.Image, box_w: int, box_h: int, align_bottom: bool = False) -> Image.Image:
    src = img.convert("RGBA")
    bbox = src.getbbox()
    if bbox:
        src = src.crop(bbox)
    sw, sh = src.size
    scale = min(box_w / max(1, sw), box_h / max(1, sh))
    nw = max(1, int(round(sw * scale)))
    nh = max(1, int(round(sh * scale)))
    resized = src.resize((nw, nh), Image.Resampling.LANCZOS)
    canvas = Image.new("RGBA", (box_w, box_h), (0, 0, 0, 0))
    dx = (box_w - nw) // 2
    dy = (box_h - nh) if align_bottom else (box_h - nh) // 2
    canvas.paste(resized, (dx, dy), resized)
    return canvas


def paste_grid_ref(
    paths: List[Optional[Path]],
    cols: int,
    rows: int,
    out_w: int,
    out_h: int,
    bg_rgb: Tuple[int, int, int],
    line_rgb: Tuple[int, int, int],
    cell_mode: str = "contain",
    line_px: int = 6,
    pad_frac: float = 0.08,
    convert_dark_ink: bool = False,
) -> Image.Image:
    img = Image.new("RGBA", (out_w, out_h), bg_rgb + (255,))
    draw = ImageDraw.Draw(img)

    usable_w = out_w - line_px * (cols + 1)
    usable_h = out_h - line_px * (rows + 1)
    cell_w = usable_w // cols
    cell_h = usable_h // rows

    for idx in range(cols * rows):
        r = idx // cols
        c = idx % cols
        x0 = line_px + c * (cell_w + line_px)
        y0 = line_px + r * (cell_h + line_px)
        p = paths[idx] if idx < len(paths) else None
        if p and p.exists():
            src = Image.open(p).convert("RGBA")
            if convert_dark_ink:
                # Flatten alpha onto white then threshold to dark ink on white
                white = Image.new("RGBA", src.size, (255, 255, 255, 255))
                white.paste(src, (0, 0), src)
                arr = np.array(white.convert("L"), dtype=np.float32)
                ink_alpha = np.clip((238.0 - arr) * 2.0, 0.0, 255.0).astype(np.uint8)
                tinted = np.zeros((arr.shape[0], arr.shape[1], 4), dtype=np.uint8)
                tinted[..., 0] = 32
                tinted[..., 1] = 22
                tinted[..., 2] = 16
                tinted[..., 3] = ink_alpha
                src = Image.fromarray(tinted, "RGBA")

            if cell_mode == "cover":
                cell = fit_cover(src, cell_w, cell_h)
                img.paste(cell, (x0, y0))
            else:
                pad_x = int(round(cell_w * pad_frac))
                pad_y = int(round(cell_h * pad_frac))
                fitted = fit_contain_rgba(src, max(8, cell_w - 2 * pad_x), max(8, cell_h - 2 * pad_y))
                img.paste(fitted, (x0 + pad_x, y0 + pad_y), fitted)

    # Draw crisp grid borders
    for c in range(cols + 1):
        x = c * (cell_w + line_px)
        draw.rectangle([x, 0, x + line_px - 1, out_h - 1], fill=line_rgb + (255,))
    for r in range(rows + 1):
        y = r * (cell_h + line_px)
        draw.rectangle([0, y, out_w - 1, y + line_px - 1], fill=line_rgb + (255,))

    return img.convert("RGB")


def cmd_prep_refs() -> None:
    cmd_backup()
    ensure_dirs()
    src_img = BACKUP_IMAGES

    # Install Hero Title Anchor immediately to bg_title.png (1280x720)
    if STYLE_ANCHOR_SRC.exists():
        title_bg = fit_cover(Image.open(STYLE_ANCHOR_SRC), 1280, 720).convert("RGB")
        title_bg.save(RES_IMAGES / "bg" / "bg_title.png", "PNG")
        print(f"[prep-refs] Installed master anchor -> {RES_IMAGES / 'bg' / 'bg_title.png'}")

    manifest: Dict[str, object] = {"cards": [], "relics": [], "potions": [], "powers": [], "intents": None, "map_icons": None, "ui": []}

    # 1. Cards: 93 unique entries sorted by class & type
    cards_data = json.load(open(RES_DATA / "cards.json", encoding="utf-8"))
    class_rank = {"Ironclad": 0, "Silent": 1, "Status": 2, "Curse": 3, "Neutral": 2}
    type_rank = {"Attack": 0, "Skill": 1, "Power": 2, "Status": 3, "Curse": 4}
    seen_arts = set()
    unique_cards = []
    for c in cards_data:
        art = c.get("art", "")
        if not art or art in seen_arts:
            continue
        seen_arts.add(art)
        unique_cards.append(c)
    unique_cards.sort(
        key=lambda c: (
            class_rank.get(c.get("class", "Neutral"), 9),
            type_rank.get(c.get("type", "Skill"), 9),
            c.get("id", ""),
        )
    )

    for s_idx in range(0, len(unique_cards), 9):
        chunk = unique_cards[s_idx : s_idx + 9]
        sheet_num = s_idx // 9 + 1
        ref_name = f"ref_cards_{sheet_num:02d}.png"
        paths = [src_img / "cards" / f"{c['art']}.png" for c in chunk]
        sheet_img = paste_grid_ref(
            paths, 3, 3, 1200, 840, bg_rgb=(18, 16, 22), line_rgb=(0, 0, 0), cell_mode="cover", line_px=6
        )
        sheet_img.save(REFS_DIR / ref_name, "PNG")
        manifest["cards"].append(
            {
                "sheet": f"cards_sheet_{sheet_num:02d}",
                "ref": str(REFS_DIR / ref_name),
                "cols": 3,
                "rows": 3,
                "items": [
                    {
                        "art": c["art"],
                        "id": c["id"],
                        "name": c.get("name", c["id"]),
                        "class": c.get("class", ""),
                        "type": c.get("type", ""),
                        "desc": c.get("desc", ""),
                    }
                    for c in chunk
                ],
            }
        )

    # 2. Relics (20) -> 3x3 (#FF00FF), 3x3 (#FF00FF), 2x1 (#FF00FF)
    relics_data = json.load(open(RES_DATA / "relics.json", encoding="utf-8"))
    relic_chunks = [
        (1, 3, 3, 1024, 1024, relics_data[0:9]),
        (2, 3, 3, 1024, 1024, relics_data[9:18]),
        (3, 2, 1, 1024, 512, relics_data[18:20]),
    ]
    for idx, cols, rows, w, h, chunk in relic_chunks:
        ref_name = f"ref_relics_{idx:02d}.png"
        paths = [src_img / "relics" / f"{r['icon']}.png" for r in chunk]
        sheet_img = paste_grid_ref(
            paths, cols, rows, w, h, bg_rgb=(255, 0, 255), line_rgb=(32, 0, 32), cell_mode="contain", line_px=6, pad_frac=0.10
        )
        sheet_img.save(REFS_DIR / ref_name, "PNG")
        manifest["relics"].append(
            {
                "sheet": f"relics_sheet_{idx:02d}",
                "ref": str(REFS_DIR / ref_name),
                "cols": cols,
                "rows": rows,
                "chroma": "magenta",
                "items": [{"icon": r["icon"], "name": r.get("name", r["id"]), "desc": r.get("desc", "")} for r in chunk],
            }
        )

    # 3. Potions (10) -> Warm (5 on #00FF00) & Cool (5 on #FF00FF)
    potions_map = {p["icon"]: p for p in json.load(open(RES_DATA / "potions.json", encoding="utf-8"))}
    warm_keys = ["potion_fire", "potion_blood", "potion_strength", "potion_fear", "potion_energy"]
    cool_keys = ["potion_block", "potion_dexterity", "potion_swift", "potion_weak", "potion_fairy"]
    for key, chroma, bg_rgb, line_rgb, p_list in [
        ("potions_warm", "green", (0, 255, 0), (0, 48, 0), warm_keys),
        ("potions_cool", "magenta", (255, 0, 255), (48, 0, 48), cool_keys),
    ]:
        ref_name = f"ref_{key}.png"
        paths = [src_img / "potions" / f"{k}.png" for k in p_list]
        sheet_img = paste_grid_ref(
            paths, 3, 2, 1152, 768, bg_rgb=bg_rgb, line_rgb=line_rgb, cell_mode="contain", line_px=6, pad_frac=0.12
        )
        sheet_img.save(REFS_DIR / ref_name, "PNG")
        manifest["potions"].append(
            {
                "sheet": f"{key}_sheet",
                "ref": str(REFS_DIR / ref_name),
                "cols": 3,
                "rows": 2,
                "chroma": chroma,
                "items": [{"icon": k, "name": potions_map.get(k, {}).get("name", k)} for k in p_list],
            }
        )

    # 4. Powers (35) -> 2 cool/neutral sheets on #FF00FF (18), 2 warm/poison/buff sheets on #00FF00/#FF00FF
    all_powers = sorted(p.stem for p in (src_img / "powers").glob("*.png"))
    green_heavy_powers = [
        p for p in all_powers
        if any(tok in p for tok in ("accuracy", "after_image", "blur", "dexterity", "envenom", "fumes", "poison", "thousand", "gain_str", "infinite"))
    ]
    other_powers = [p for p in all_powers if p not in green_heavy_powers]
    # Split so sheets 1-2 (magenta bg) take cool/green powers; sheets 3-4 (green bg) take warm/red/purple powers
    mag_list = green_heavy_powers + other_powers[: max(0, 18 - len(green_heavy_powers))]
    grn_list = [p for p in all_powers if p not in mag_list]
    power_groups = [
        (1, "magenta", (255, 0, 255), (40, 0, 40), mag_list[0:9]),
        (2, "magenta", (255, 0, 255), (40, 0, 40), mag_list[9:18]),
        (3, "green", (0, 255, 0), (0, 40, 0), grn_list[0:9]),
        (4, "green", (0, 255, 0), (0, 40, 0), grn_list[9:18]),
    ]
    for idx, chroma, bg_rgb, line_rgb, chunk in power_groups:
        ref_name = f"ref_powers_{idx:02d}.png"
        paths = [src_img / "powers" / f"{k}.png" for k in chunk]
        sheet_img = paste_grid_ref(
            paths, 3, 3, 1024, 1024, bg_rgb=bg_rgb, line_rgb=line_rgb, cell_mode="contain", line_px=6, pad_frac=0.14
        )
        sheet_img.save(REFS_DIR / ref_name, "PNG")
        manifest["powers"].append(
            {"sheet": f"powers_sheet_{idx:02d}", "ref": str(REFS_DIR / ref_name), "cols": 3, "rows": 3, "chroma": chroma, "items": chunk}
        )

    # 5. Intents (9) on #00FF00
    intent_names = sorted(p.stem for p in (src_img / "intents").glob("*.png"))
    paste_grid_ref(
        [src_img / "intents" / f"{k}.png" for k in intent_names],
        3, 3, 1024, 1024, bg_rgb=(0, 255, 0), line_rgb=(0, 40, 0), cell_mode="contain", line_px=6, pad_frac=0.12
    ).save(REFS_DIR / "ref_intents.png", "PNG")
    manifest["intents"] = {"sheet": "intents_sheet", "ref": str(REFS_DIR / "ref_intents.png"), "cols": 3, "rows": 3, "chroma": "green", "items": intent_names}

    # 6. Map icons (9) dark ink on #FFFFFF
    map_names = [
        "map_monster", "map_elite", "map_rest",
        "map_shop", "map_treasure", "map_event",
        "map_boss_slime", "map_boss_guardian", "map_boss_hexaghost",
    ]
    paste_grid_ref(
        [src_img / "map" / f"{k}.png" for k in map_names],
        3, 3, 1024, 1024, bg_rgb=(255, 255, 255), line_rgb=(215, 215, 215),
        cell_mode="contain", line_px=6, pad_frac=0.14, convert_dark_ink=True
    ).save(REFS_DIR / "ref_map_icons.png", "PNG")
    manifest["map_icons"] = {"sheet": "map_icons_sheet", "ref": str(REFS_DIR / "ref_map_icons.png"), "cols": 3, "rows": 3, "chroma": "white_ink", "items": map_names}

    # 7. UI icon sheets (chests, char crests, hud icons)
    paste_grid_ref(
        [src_img / "ui" / "chest_closed.png", src_img / "ui" / "chest_open.png"],
        2, 1, 1280, 720, bg_rgb=(0, 255, 0), line_rgb=(0, 48, 0), cell_mode="contain", line_px=8, pad_frac=0.10
    ).save(REFS_DIR / "ref_chests.png", "PNG")

    paste_grid_ref(
        [src_img / "ui" / "char_btn_ironclad.png", src_img / "ui" / "char_btn_silent.png"],
        2, 1, 1280, 720, bg_rgb=(255, 0, 255), line_rgb=(48, 0, 48), cell_mode="contain", line_px=8, pad_frac=0.10
    ).save(REFS_DIR / "ref_char_crests.png", "PNG")

    hud_items = ["ui_heart", "ui_gold", "ui_block", "pile_draw", "pile_discard", "pile_exhaust", "hud_deck", "hud_map", "sale_tag"]
    paste_grid_ref(
        [src_img / "ui" / f"{k}.png" for k in hud_items],
        3, 3, 1024, 1024, bg_rgb=(0, 255, 0), line_rgb=(0, 48, 0), cell_mode="contain", line_px=6, pad_frac=0.14
    ).save(REFS_DIR / "ref_hud_icons.png", "PNG")

    manifest["ui"] = [
        {"sheet": "ui_chests_sheet", "ref": str(REFS_DIR / "ref_chests.png"), "cols": 2, "rows": 1, "chroma": "green", "items": ["chest_closed", "chest_open"]},
        {"sheet": "ui_char_crests_sheet", "ref": str(REFS_DIR / "ref_char_crests.png"), "cols": 2, "rows": 1, "chroma": "magenta", "items": ["char_btn_ironclad", "char_btn_silent"]},
        {"sheet": "ui_hud_icons_sheet", "ref": str(REFS_DIR / "ref_hud_icons.png"), "cols": 3, "rows": 3, "chroma": "green", "items": hud_items},
    ]

    with open(MANIFEST_PATH, "w", encoding="utf-8") as f:
        json.dump(manifest, f, indent=2, ensure_ascii=False)
    print(f"[prep-refs] Prepared {len(manifest['cards'])} card sheets, {len(manifest['relics'])} relic sheets, "
          f"{len(manifest['potions'])} potion sheets, {len(manifest['powers'])} power sheets, intents, map, and UI refs -> {MANIFEST_PATH}")


def cmd_prep_compact_refs() -> None:
    cmd_backup()
    ensure_dirs()
    src_img = BACKUP_IMAGES
    compact: Dict[str, object] = {"events_rem": None, "chests_crests": None, "sprites": [], "relics": [], "powers": [], "cards": []}

    # Wave A1: Remaining 3 events in 2x2 opaque sheet (1024x1024)
    ev_items = ["event_scrap_ooze", "event_shining_light", "event_the_cleric"]
    paste_grid_ref(
        [src_img / "events" / f"{k}.png" for k in ev_items],
        2, 2, 1024, 1024, bg_rgb=(16, 18, 26), line_rgb=(0, 0, 0), cell_mode="cover", line_px=6
    ).save(REFS_DIR / "ref_events_rem_2x2.png", "PNG")
    compact["events_rem"] = {"ref": str(REFS_DIR / "ref_events_rem_2x2.png"), "cols": 2, "rows": 2, "items": ev_items}

    # Wave A1: Chests + Character Crests in 2x2 on #FF00FF (1024x1024)
    cc_items = ["chest_closed", "chest_open", "char_btn_ironclad", "char_btn_silent"]
    paste_grid_ref(
        [src_img / "ui" / f"{k}.png" for k in cc_items],
        2, 2, 1024, 1024, bg_rgb=(255, 0, 255), line_rgb=(36, 0, 36), cell_mode="contain", line_px=6, pad_frac=0.10
    ).save(REFS_DIR / "ref_chests_crests_2x2.png", "PNG")
    compact["chests_crests"] = {"ref": str(REFS_DIR / "ref_chests_crests_2x2.png"), "cols": 2, "rows": 2, "chroma": "magenta", "items": cc_items}

    # Wave A2: All 18 unique combat sprites across 3 sheets (3x2, 1344x768)
    sprite_groups = [
        ("sprites_green_1", "green", (0, 255, 0), (0, 44, 0), [
            "hero_ironclad", "enemy_jawworm", "enemy_cultist", "enemy_red_louse", "enemy_looter", "enemy_sentry"
        ]),
        ("sprites_green_2", "green", (0, 255, 0), (0, 44, 0), [
            "enemy_gremlin_nob", "enemy_lagavulin", "enemy_spike_slime_m", "enemy_spike_slime_l", "enemy_boss_guardian", "enemy_boss_slime"
        ]),
        ("sprites_magenta", "magenta", (255, 0, 255), (44, 0, 44), [
            "hero_silent", "enemy_green_louse", "enemy_acid_slime_m", "enemy_acid_slime_l", "enemy_fungibeast", "enemy_boss_hexaghost"
        ]),
    ]
    for sname, chroma, bg_rgb, line_rgb, skeys in sprite_groups:
        ref_name = f"ref_{sname}.png"
        paths = [src_img / "sprites" / f"{k}.png" for k in skeys]
        paste_grid_ref(
            paths, 3, 2, 1344, 768, bg_rgb=bg_rgb, line_rgb=line_rgb, cell_mode="contain", line_px=6, pad_frac=0.08
        ).save(REFS_DIR / ref_name, "PNG")
        items_meta = []
        for k in skeys:
            sp_p = src_img / "sprites" / f"{k}.png"
            with Image.open(sp_p) as sp_im:
                tw, th = sp_im.size
            items_meta.append({"key": k, "width": tw, "height": th, "facing": "RIGHT" if k.startswith("hero_") else "LEFT"})
        compact["sprites"].append({"sheet": sname, "ref": str(REFS_DIR / ref_name), "cols": 3, "rows": 2, "chroma": chroma, "items": items_meta})

    # Wave B: Relics (20) -> 4x3 (1344x768) & 4x2 (1344x672) on #FF00FF
    relics_data = json.load(open(RES_DATA / "relics.json", encoding="utf-8"))
    for idx, cols, rows, w, h, chunk in [
        (1, 4, 3, 1344, 768, relics_data[0:12]),
        (2, 4, 2, 1344, 672, relics_data[12:20]),
    ]:
        ref_name = f"ref_relics_compact_{idx:02d}.png"
        paste_grid_ref(
            [src_img / "relics" / f"{r['icon']}.png" for r in chunk],
            cols, rows, w, h, bg_rgb=(255, 0, 255), line_rgb=(36, 0, 36), cell_mode="contain", line_px=6, pad_frac=0.10
        ).save(REFS_DIR / ref_name, "PNG")
        compact["relics"].append({
            "sheet": f"relics_compact_{idx:02d}",
            "ref": str(REFS_DIR / ref_name),
            "cols": cols, "rows": rows, "chroma": "magenta",
            "items": [{"icon": r["icon"], "name": r.get("name", r["id"]), "desc": r.get("desc", "")} for r in chunk],
        })

    # Wave B: Powers (35) -> 3 compact 4x3 sheets (1344x768)
    all_powers = sorted(p.stem for p in (src_img / "powers").glob("*.png"))
    cool_powers = [
        p for p in all_powers
        if any(tok in p for tok in ("accuracy", "after_image", "blur", "dexterity", "envenom", "fumes", "poison", "thousand", "gain_str", "infinite", "spore", "curl_up"))
    ]
    rem_powers = [p for p in all_powers if p not in cool_powers]
    pw_groups = [
        (1, "magenta", (255, 0, 255), (36, 0, 36), cool_powers[:12]),
        (2, "magenta", (255, 0, 255), (36, 0, 36), (cool_powers[12:] + rem_powers)[:12]),
        (3, "green",   (0, 255, 0),   (0, 44, 0),  rem_powers[max(0, 12 - len(cool_powers[12:])):]),
    ]
    for idx, chroma, bg_rgb, line_rgb, chunk in pw_groups:
        ref_name = f"ref_powers_compact_{idx:02d}.png"
        paste_grid_ref(
            [src_img / "powers" / f"{k}.png" for k in chunk],
            4, 3, 1344, 768, bg_rgb=bg_rgb, line_rgb=line_rgb, cell_mode="contain", line_px=6, pad_frac=0.14
        ).save(REFS_DIR / ref_name, "PNG")
        compact["powers"].append({"sheet": f"powers_compact_{idx:02d}", "ref": str(REFS_DIR / ref_name), "cols": 4, "rows": 3, "chroma": chroma, "items": chunk})

    # Wave C: Cards (93) -> 8 compact 4x3 sheets (1344x768)
    cards_data = json.load(open(RES_DATA / "cards.json", encoding="utf-8"))
    class_rank = {"Ironclad": 0, "Silent": 1, "Status": 2, "Curse": 3, "Neutral": 2}
    type_rank = {"Attack": 0, "Skill": 1, "Power": 2, "Status": 3, "Curse": 4}
    seen_arts = set()
    unique_cards = []
    for c in cards_data:
        art = c.get("art", "")
        if not art or art in seen_arts:
            continue
        seen_arts.add(art)
        unique_cards.append(c)
    unique_cards.sort(key=lambda c: (class_rank.get(c.get("class", "Neutral"), 9), type_rank.get(c.get("type", "Skill"), 9), c.get("id", "")))

    for s_idx in range(0, len(unique_cards), 12):
        chunk = unique_cards[s_idx : s_idx + 12]
        sheet_num = s_idx // 12 + 1
        ref_name = f"ref_cards_compact_{sheet_num:02d}.png"
        paste_grid_ref(
            [src_img / "cards" / f"{c['art']}.png" for c in chunk],
            4, 3, 1344, 768, bg_rgb=(18, 16, 22), line_rgb=(0, 0, 0), cell_mode="cover", line_px=6
        ).save(REFS_DIR / ref_name, "PNG")
        compact["cards"].append({
            "sheet": f"cards_compact_{sheet_num:02d}",
            "ref": str(REFS_DIR / ref_name),
            "cols": 4, "rows": 3,
            "items": [{"art": c["art"], "id": c["id"], "name": c.get("name", c["id"]), "type": c.get("type", ""), "desc": c.get("desc", "")} for c in chunk],
        })

    c_path = RAW_ROOT / "compact_manifest.json"
    with open(c_path, "w", encoding="utf-8") as f:
        json.dump(compact, f, indent=2, ensure_ascii=False)
    print(f"[prep-compact-refs] Prepared compact refs (3 sprite sheets, {len(compact['relics'])} relic sheets, "
          f"{len(compact['powers'])} power sheets, {len(compact['cards'])} card sheets) -> {c_path}")


def _auto_chroma_bg(arr: np.ndarray, mode: str) -> Tuple[np.ndarray, np.ndarray]:
    """Border-connected BFS chroma key + anti-aliased transition & color despill."""
    h, w, _ = arr.shape
    rgb = arr[..., :3].astype(np.float32)

    # Sample corner patches to get exact generated chroma color
    m = max(3, min(h, w) // 24)
    samples = np.concatenate([
        rgb[:m, :m].reshape(-1, 3),
        rgb[:m, -m:].reshape(-1, 3),
        rgb[-m:, :m].reshape(-1, 3),
        rgb[-m:, -m:].reshape(-1, 3),
    ], axis=0)
    bg_color = np.median(samples, axis=0)

    r, g, b = rgb[..., 0], rgb[..., 1], rgb[..., 2]
    dist_corner = np.sqrt(np.sum((rgb - bg_color) ** 2, axis=-1))

    if mode == "green":
        pure = np.array([0.0, 255.0, 0.0], dtype=np.float32)
        dist_pure = np.sqrt(np.sum((rgb - pure) ** 2, axis=-1))
        dom = g - np.maximum(r, b)
        cand_bg = ((dist_corner < 88.0) | (dist_pure < 105.0) | (dom > 32.0)) & (g > 72.0)
        soft_bg = cand_bg | ((dom > 12.0) & (g > 60.0))
        strict_hole = (dom > 110.0) & (g > 175.0) & (r < 75.0) & (b < 75.0)
    else:  # magenta / magenta_strict (preserves violet/purple hues inside foreground)
        pure = np.array([255.0, 0.0, 255.0], dtype=np.float32)
        dist_pure = np.sqrt(np.sum((rgb - pure) ** 2, axis=-1))
        dom = np.minimum(r, b) - g
        if mode == "magenta_strict":
            balanced = np.abs(r - b) < 70.0
            cand_bg = ((dist_corner < 72.0) | (dist_pure < 86.0) | (dom > 115.0)) & balanced & (r > 120.0) & (b > 120.0)
            soft_bg = cand_bg | ((dom > 72.0) & balanced & (np.minimum(r, b) > 105.0))
            strict_hole = (dom > 155.0) & balanced & (r > 200.0) & (b > 200.0) & (g < 45.0)
        else:
            cand_bg = ((dist_corner < 92.0) | (dist_pure < 110.0) | (dom > 34.0)) & (r > 78.0) & (b > 78.0)
            soft_bg = cand_bg | ((dom > 12.0) & (np.minimum(r, b) > 65.0))
            strict_hole = (dom > 115.0) & (r > 180.0) & (b > 180.0) & (g < 75.0)

    # Flood-fill from outer borders AND strict enclosed pure-chroma pockets (between arms, horns, legs)
    visited = np.zeros((h, w), dtype=bool)
    q: deque = deque()
    for x in range(w):
        for y in (0, h - 1):
            if cand_bg[y, x] and not visited[y, x]:
                visited[y, x] = True
                q.append((y, x))
    for y in range(h):
        for x in (0, w - 1):
            if cand_bg[y, x] and not visited[y, x]:
                visited[y, x] = True
                q.append((y, x))
    hy, hx = np.where(strict_hole & cand_bg)
    for y, x in zip(hy.tolist(), hx.tolist()):
        if not visited[y, x]:
            visited[y, x] = True
            q.append((y, x))

    while q:
        cy, cx = q.popleft()
        for ny, nx in ((cy - 1, cx), (cy + 1, cx), (cy, cx - 1), (cy, cx + 1)):
            if 0 <= ny < h and 0 <= nx < w and not visited[ny, nx] and cand_bg[ny, nx]:
                visited[ny, nx] = True
                q.append((ny, nx))

    alpha = np.where(visited, 0, 255).astype(np.uint8)

    # Anti-alias & despill 2px halo adjacent to removed background
    vis_u8 = Image.fromarray((visited.astype(np.uint8) * 255), "L")
    ring1 = np.array(vis_u8.filter(ImageFilter.MaxFilter(3))) > 0
    ring2 = np.array(vis_u8.filter(ImageFilter.MaxFilter(5))) > 0
    edge = (~visited) & ring2

    out_rgb = rgb.copy()
    if mode == "green":
        # Despill edge green & attenuate soft background bleed
        dom_edge = np.maximum(0.0, g - np.maximum(r, b))
        edge_soft = edge & soft_bg
        alpha = np.where(edge & ring1 & (dom_edge > 20.0), 40, alpha)
        alpha = np.where(edge_soft & (dom_edge > 8.0), np.clip(255.0 - dom_edge * 3.8, 48, 235).astype(np.uint8), alpha)
        out_rgb[..., 1] = np.where(edge, np.minimum(g, np.maximum(r, b)), g)
        # Pull fringe slightly toward crisp dark ink outline
        dark_mask = edge & (alpha < 180)
        out_rgb[dark_mask] *= 0.45
    else:
        dom_edge = np.maximum(0.0, np.minimum(r, b) - g)
        edge_soft = edge & soft_bg
        alpha = np.where(edge & ring1 & (dom_edge > 20.0), 40, alpha)
        alpha = np.where(edge_soft & (dom_edge > 8.0), np.clip(255.0 - dom_edge * 3.8, 48, 235).astype(np.uint8), alpha)
        max_rb = np.minimum(r, g + 10.0)
        max_bb = np.minimum(b, g + 10.0)
        out_rgb[..., 0] = np.where(edge, max_rb, r)
        out_rgb[..., 2] = np.where(edge, max_bb, b)
        dark_mask = edge & (alpha < 180)
        out_rgb[dark_mask] *= 0.45

    # Remove tiny isolated chroma islands smaller than 25px touching edge
    out = np.zeros((h, w, 4), dtype=np.uint8)
    out[..., :3] = np.clip(out_rgb, 0, 255).astype(np.uint8)
    out[..., 3] = alpha
    return out, visited


def extract_chroma_object(
    src_img: Image.Image,
    mode: str,
    target_w: int,
    target_h: int,
    align_bottom: bool = False,
    pad: int = 4,
    inset_frac: float = 0.03,
) -> Image.Image:
    im = src_img.convert("RGBA")
    w, h = im.size
    if inset_frac > 0:
        ix = int(round(w * inset_frac))
        iy = int(round(h * inset_frac))
        im = im.crop((ix, iy, max(ix + 16, w - ix), max(iy + 16, h - iy)))
    arr = np.array(im)
    if mode == "white_ink":
        gray = np.array(im.convert("L"), dtype=np.float32)
        alpha = np.clip((236.0 - gray) * 1.9, 0.0, 255.0).astype(np.uint8)
        out = np.zeros_like(arr)
        out[..., 0] = 36
        out[..., 1] = 26
        out[..., 2] = 18
        out[..., 3] = alpha
    else:
        out, _ = _auto_chroma_bg(arr, mode)

    rgba = Image.fromarray(out, "RGBA")
    # Crop strictly to visible content
    alpha_band = rgba.split()[-1].point(lambda a: 255 if a > 20 else 0)
    bbox = alpha_band.getbbox()
    if bbox:
        rgba = rgba.crop(bbox)
    canvas = fit_contain_rgba(rgba, max(8, target_w - 2 * pad), max(8, target_h - 2 * pad), align_bottom=align_bottom)
    final = Image.new("RGBA", (target_w, target_h), (0, 0, 0, 0))
    dy = (target_h - pad - canvas.height) if align_bottom else pad
    final.paste(canvas, (pad, max(0, dy)), canvas)
    return final


def split_grid_cells(sheet_img: Image.Image, cols: int, rows: int, trim_frac: float = 0.035) -> List[Image.Image]:
    w, h = sheet_img.size
    cw = w / cols
    ch = h / rows
    cells = []
    for r in range(rows):
        for c in range(cols):
            x0 = c * cw + cw * trim_frac
            y0 = r * ch + ch * trim_frac
            x1 = (c + 1) * cw - cw * trim_frac
            y1 = (r + 1) * ch - ch * trim_frac
            cells.append(sheet_img.crop((int(round(x0)), int(round(y0)), int(round(x1)), int(round(y1)))))
    return cells


def cmd_cutout_sprite(args: argparse.Namespace) -> None:
    im = Image.open(args.input)
    out = extract_chroma_object(
        im,
        mode=args.chroma,
        target_w=args.width,
        target_h=args.height,
        align_bottom=args.bottom,
        pad=args.pad,
        inset_frac=0.0,
    )
    Path(args.output).parent.mkdir(parents=True, exist_ok=True)
    out.save(args.output, "PNG")
    print(f"[cutout-sprite] {args.input} -> {args.output} ({args.width}x{args.height})")


def cmd_slice_grid(args: argparse.Namespace) -> None:
    im = Image.open(args.input).convert("RGBA")
    names = [n.strip() for n in args.names.split(",") if n.strip()]
    cells = split_grid_cells(im, args.cols, args.rows, trim_frac=args.trim)
    out_dir = Path(args.out_dir)
    out_dir.mkdir(parents=True, exist_ok=True)
    for idx, name in enumerate(names):
        if idx >= len(cells):
            break
        cell = cells[idx]
        if args.chroma == "opaque":
            out = fit_cover(cell, args.width, args.height).convert("RGB")
        else:
            out = extract_chroma_object(
                cell,
                mode=args.chroma,
                target_w=args.width,
                target_h=args.height,
                align_bottom=args.bottom,
                pad=args.pad,
                inset_frac=0.015,
            )
        dest = out_dir / f"{name}.png"
        out.save(dest, "PNG")
        print(f"  sliced [{idx}] -> {dest}")


def cmd_sync_aliases() -> None:
    for alias, canon in CARD_ALIASES.items():
        src = RES_IMAGES / "cards" / f"{canon}.png"
        if src.exists():
            shutil.copyfile(src, RES_IMAGES / "cards" / f"{alias}.png")
    for alias, canon in SPRITE_ALIASES.items():
        src = RES_IMAGES / "sprites" / f"{canon}.png"
        if src.exists():
            shutil.copyfile(src, RES_IMAGES / "sprites" / f"{alias}.png")
    for alias, canon in MAP_ALIASES.items():
        src = RES_IMAGES / "map" / f"{canon}.png"
        if src.exists():
            shutil.copyfile(src, RES_IMAGES / "map" / f"{alias}.png")
    print("[sync-aliases] Card, Sprite, and Map aliases synchronized.")


def _rounded_mask(size: Tuple[int, int], box: Tuple[int, int, int, int], radius: int) -> Image.Image:
    m = Image.new("L", size, 0)
    d = ImageDraw.Draw(m)
    d.rounded_rectangle(box, radius=radius, fill=255)
    return m


def _punch_cutout(img: Image.Image, cutout_type: str) -> Image.Image:
    w, h = img.size
    mask = Image.new("L", (w, h), 255)
    d = ImageDraw.Draw(mask)
    if cutout_type == "attack":
        poly = [(26, 56), (72, 51), (120, 49), (168, 51), (214, 56), (214, 160), (120, 185), (26, 160)]
        d.polygon(poly, fill=0)
    elif cutout_type == "power":
        d.ellipse([36, 50, 204, 186], fill=0)
    else:
        d.rounded_rectangle([26, 51, 214, 178], radius=13, fill=0)
    rgba = img.convert("RGBA")
    r, g, b, a = rgba.split()
    a = Image.fromarray(np.minimum(np.array(a), np.array(mask)), "L")
    rgba.putalpha(a)
    return rgba


def _tile_texture(tex: Image.Image, w: int, h: int) -> Image.Image:
    t = fit_cover(tex, w, h).convert("RGBA")
    return t


def _tint_material(tex: Image.Image, target_rgb: Tuple[int, int, int], strength: float = 0.72) -> Image.Image:
    arr = np.array(tex.convert("RGB"), dtype=np.float32)
    lum = (0.299 * arr[..., 0] + 0.587 * arr[..., 1] + 0.114 * arr[..., 2]) / 255.0
    lum = np.clip((lum - 0.5) * 1.15 + 0.52, 0.18, 1.0)
    tr, tg, tb = target_rgb
    tinted = np.stack([tr * lum, tg * lum, tb * lum], axis=-1)
    blended = np.clip(arr * (1.0 - strength) + tinted * strength, 0, 255).astype(np.uint8)
    return Image.fromarray(blended, "RGB").convert("RGBA")


def cmd_compose_ui() -> None:
    """Re-texture functional UI & card frames cleanly using Nano Banana material sheets."""
    mat_card_path = RAW_DIR / "ui_materials_card.png"
    mat_orb_path = RAW_DIR / "ui_materials_orb.png"
    if not mat_card_path.exists() or not mat_orb_path.exists():
        print("[compose-ui] Material sheets missing; skipping texture overlay.")
        return

    card_cells = split_grid_cells(Image.open(mat_card_path).convert("RGBA"), 2, 2, trim_frac=0.05)
    orb_cells = split_grid_cells(Image.open(mat_orb_path).convert("RGBA"), 2, 2, trim_frac=0.05)
    # cell0=crimson, cell1=emerald, cell2=dark slate parchment, cell3=burnished gold metal
    tex_red = card_cells[0]
    tex_green = card_cells[1]
    tex_stone = card_cells[2]
    tex_gold = card_cells[3]
    # orb sheet: cell0=bronze metal, cell1=fiery magma swirl, cell2=jade swirl, cell3=arcane silver-steel
    tex_bronze = orb_cells[0]
    tex_fire = orb_cells[1]
    tex_jade = orb_cells[2]
    tex_steel = orb_cells[3]

    # Blend painterly grain onto generated card frames preserving exact portrait cutout & shadow!
    frame_map = {
        "card_frame_attack.png": (tex_red, (148, 42, 44), "attack"),
        "card_frame_skill.png": (tex_red, (148, 42, 44), "skill"),
        "card_frame_power.png": (tex_red, (148, 42, 44), "power"),
        "card_frame_silent_attack.png": (tex_green, (56, 108, 46), "attack"),
        "card_frame_silent_skill.png": (tex_green, (56, 108, 46), "skill"),
        "card_frame_silent_power.png": (tex_green, (56, 108, 46), "power"),
        "card_frame_status.png": (tex_stone, (92, 96, 108), "skill"),
        "card_frame_curse.png": (tex_stone, (58, 40, 76), "skill"),
    }
    for fname, (src_tex, tint_rgb, cutout_type) in frame_map.items():
        p = RES_IMAGES / "cards" / fname
        if not p.exists():
            continue
        base = Image.open(p).convert("RGBA")
        mat = _tint_material(_tile_texture(src_tex, 240, 330), tint_rgb, strength=0.75)
        stone_mat = _tint_material(_tile_texture(tex_stone, 240, 330), (42, 38, 40), strength=0.82)
        b_arr = np.array(base, dtype=np.float32)
        m_arr = np.array(mat, dtype=np.float32)
        # Apply painterly card surface inside outer bevel & keep description box textured dark charcoal stone
        alpha = b_arr[..., 3:4] / 255.0
        mixed = b_arr[..., :3] * 0.58 + m_arr[..., :3] * 0.42
        # Darken desc recess area (x=28..212, y=194..304) cleanly with stone_mat
        s_arr = np.array(stone_mat, dtype=np.float32)
        desc_mask = np.zeros((330, 240, 1), dtype=np.float32)
        desc_mask[194:304, 28:212, 0] = 1.0
        mixed = mixed * (1.0 - desc_mask * 0.55) + s_arr[..., :3] * (desc_mask * 0.55)
        out = np.concatenate([np.clip(mixed, 0, 255), b_arr[..., 3:4] * alpha], axis=-1)
        # Restore exact base alpha cleanly
        out[..., 3] = b_arr[..., 3]
        composed = _punch_cutout(Image.fromarray(out.astype(np.uint8), "RGBA"), cutout_type)
        composed.save(p, "PNG")

    # Infuse painterly brushwork into banners, rims, cost orbs, energy orbs & UI buttons/panels
    def blend_existing(path: Path, src_tex: Image.Image, weight: float = 0.34, bright: float = 1.0) -> None:
        if not path.exists():
            return
        base = Image.open(path).convert("RGBA")
        mat = fit_cover(src_tex, base.width, base.height).convert("RGBA")
        b = np.array(base, dtype=np.float32)
        m = np.array(mat, dtype=np.float32) * bright
        res = b.copy()
        res[..., :3] = np.clip(b[..., :3] * (1.0 - weight) + m[..., :3] * weight, 0, 255)
        Image.fromarray(res.astype(np.uint8), "RGBA").save(path, "PNG")

    blend_existing(RES_IMAGES / "cards" / "banner_common.png", tex_steel, 0.30, 1.05)
    blend_existing(RES_IMAGES / "cards" / "banner_uncommon.png", tex_steel, 0.28, 1.0)
    blend_existing(RES_IMAGES / "cards" / "banner_rare.png", tex_gold, 0.38, 1.08)
    for rim_p in (RES_IMAGES / "cards").glob("rim_*_*.png"):
        if "_rare" in rim_p.name:
            blend_existing(rim_p, tex_gold, 0.36, 1.08)
        elif "_uncommon" in rim_p.name:
            blend_existing(rim_p, tex_steel, 0.30, 1.05)
        else:
            blend_existing(rim_p, tex_steel, 0.25, 1.0)

    blend_existing(RES_IMAGES / "cards" / "cost_orb.png", tex_fire, 0.38, 1.05)
    blend_existing(RES_IMAGES / "cards" / "cost_orb_silent.png", tex_jade, 0.38, 1.05)
    blend_existing(RES_IMAGES / "ui" / "energy_orb_ironclad_bg.png", tex_fire, 0.45, 1.08)
    blend_existing(RES_IMAGES / "ui" / "energy_orb_ironclad_swirl.png", tex_fire, 0.40, 1.15)
    blend_existing(RES_IMAGES / "ui" / "energy_orb_ironclad_ring.png", tex_bronze, 0.42, 1.06)
    blend_existing(RES_IMAGES / "ui" / "energy_orb_silent_bg.png", tex_jade, 0.45, 1.06)
    blend_existing(RES_IMAGES / "ui" / "energy_orb_silent_swirl.png", tex_jade, 0.40, 1.15)
    blend_existing(RES_IMAGES / "ui" / "energy_orb_silent_ring.png", tex_steel, 0.40, 1.05)
    blend_existing(RES_IMAGES / "ui" / "panel_dark.png", tex_stone, 0.34, 0.82)
    blend_existing(RES_IMAGES / "ui" / "btn_primary.png", tex_red, 0.32, 1.0)
    blend_existing(RES_IMAGES / "ui" / "btn_primary_pressed.png", tex_red, 0.32, 0.88)
    blend_existing(RES_IMAGES / "ui" / "btn_end_turn.png", tex_steel, 0.32, 0.92)
    blend_existing(RES_IMAGES / "ui" / "btn_end_turn_pressed.png", tex_steel, 0.32, 0.82)
    blend_existing(RES_IMAGES / "ui" / "hp_bar_frame.png", tex_bronze, 0.36, 1.02)
    blend_existing(RES_IMAGES / "ui" / "hp_bar_frame_block.png", tex_steel, 0.34, 1.12)
    blend_existing(RES_IMAGES / "ui" / "hp_bar_fill.png", tex_red, 0.28, 1.15)

    # Remaster map_ring (glowing golden ink ring) and map_check (bold hand-painted crimson brush ring) & targeting arrows cleanly
    d_arr = np.array(Image.open(RES_IMAGES / "ui" / "arrow_head.png").convert("RGBA"), dtype=np.float32)
    f_tile = np.array(fit_cover(tex_fire, d_arr.shape[1], d_arr.shape[0]).convert("RGB"), dtype=np.float32)
    d_arr[..., :3] = np.clip(d_arr[..., :3] * 0.65 + f_tile * 0.35, 0, 255)
    Image.fromarray(d_arr.astype(np.uint8), "RGBA").save(RES_IMAGES / "ui" / "arrow_head.png", "PNG")
    print("[compose-ui] Applied Nano Banana textures to card frames, orbs, banners, buttons, panels, and HP frames.")


def _recolor_rgba_hue(img: Image.Image, target_rgb: Tuple[int, int, int], strength: float = 0.80) -> Image.Image:
    """Shift hue while preserving shading luminance and alpha channel."""
    rgba = img.convert("RGBA")
    arr = np.array(rgba, dtype=np.float32)
    lum = (0.299 * arr[..., 0] + 0.587 * arr[..., 1] + 0.114 * arr[..., 2]) / 255.0
    lum = np.clip(lum * 1.12, 0.08, 1.15)
    tr, tg, tb = target_rgb
    recolored = np.stack([tr * lum, tg * lum, tb * lum], axis=-1)
    out = arr.copy()
    out[..., :3] = np.clip(arr[..., :3] * (1.0 - strength) + recolored * strength, 0, 255)
    return Image.fromarray(out.astype(np.uint8), "RGBA")


def _load_card_materials() -> tuple[Image.Image | None, Image.Image | None]:
    mat_card_path = RAW_DIR / "ui_materials_card.png"
    mat_orb_path = RAW_DIR / "ui_materials_orb.png"
    tex_stone = None
    tex_steel = None
    if mat_card_path.exists() and mat_orb_path.exists():
        card_cells = split_grid_cells(Image.open(mat_card_path).convert("RGBA"), 2, 2, trim_frac=0.05)
        orb_cells = split_grid_cells(Image.open(mat_orb_path).convert("RGBA"), 2, 2, trim_frac=0.05)
        tex_stone = card_cells[2]
        tex_steel = orb_cells[3]
    return tex_stone, tex_steel


def _build_class_card_frames(cls_tag: str, tint_rgb: tuple[int, int, int], grain_tex: Image.Image | None, strength: float = 0.84) -> None:
    for ctype in ("attack", "skill", "power"):
        src = RES_IMAGES / "cards" / f"card_frame_{ctype}.png"
        dst = RES_IMAGES / "cards" / f"card_frame_{cls_tag}_{ctype}.png"
        if not src.exists():
            continue
        recolored = _recolor_rgba_hue(Image.open(src), tint_rgb, strength=strength)
        if grain_tex is not None:
            b_arr = np.array(recolored, dtype=np.float32)
            mat = _tint_material(_tile_texture(grain_tex, 240, 330), tint_rgb, strength=0.72)
            m_arr = np.array(mat, dtype=np.float32)
            b_arr[..., :3] = np.clip(b_arr[..., :3] * 0.72 + m_arr[..., :3] * 0.28, 0, 255)
            recolored = Image.fromarray(b_arr.astype(np.uint8), "RGBA")
        _punch_cutout(recolored, ctype).save(dst, "PNG")


def cmd_compose_expansion_ui() -> None:
    """Generate Necrobinder & Regent card frames, cost orbs, and energy orbs from existing Nano Banana materials."""
    tex_stone, tex_steel = _load_card_materials()

    for cls_tag, tint_rgb, grain_tex in [
        ("necro",  (96, 46, 138),  tex_stone),
        ("regent", (46, 84, 152),  tex_steel),
    ]:
        _build_class_card_frames(cls_tag, tint_rgb, grain_tex)

    cost_base = RES_IMAGES / "cards" / "cost_orb.png"
    if cost_base.exists():
        _recolor_rgba_hue(Image.open(cost_base), (146, 82, 210), 0.85).save(RES_IMAGES / "cards" / "cost_orb_necro.png", "PNG")
        _recolor_rgba_hue(Image.open(cost_base), (72, 162, 240), 0.85).save(RES_IMAGES / "cards" / "cost_orb_regent.png", "PNG")

    for layer, weight, rgb_n, rgb_r in [
        ("bg",    0.88, (118, 48, 178),  (42, 108, 212)),
        ("swirl", 0.90, (192, 128, 255), (128, 220, 255)),
        ("ring",  0.80, (148, 122, 188), (222, 188, 92)),
    ]:
        src = RES_IMAGES / "ui" / f"energy_orb_ironclad_{layer}.png"
        if src.exists():
            _recolor_rgba_hue(Image.open(src), rgb_n, weight).save(RES_IMAGES / "ui" / f"energy_orb_necro_{layer}.png", "PNG")
            _recolor_rgba_hue(Image.open(src), rgb_r, weight).save(RES_IMAGES / "ui" / f"energy_orb_regent_{layer}.png", "PNG")

    print("[compose-expansion-ui] Generated Necrobinder & Regent card frames, cost orbs, and energy orbs.")


def cmd_compose_colorless_ui() -> None:
    """Generate brushed silver-slate Colorless card frames and fallback orb."""
    _, tex_steel = _load_card_materials()
    _build_class_card_frames("colorless", (132, 138, 148), tex_steel, strength=0.88)
    print("[compose-colorless-ui] Generated silver-slate Colorless card frames.")


EXP_SPRITE_SHEETS = [
    {
        "sheet": "exp_sprites_1",
        "cols": 3,
        "rows": 2,
        "chroma": "green",
        "items": [
            {"dir": "sprites", "key": "hero_necrobinder", "w": 240, "h": 280, "mirror": True},
            {"dir": "sprites", "key": "hero_regent",      "w": 240, "h": 280, "mirror": True},
            {"dir": "sprites", "key": "summon_osty",      "w": 150, "h": 170, "mirror": True},
            {"dir": "sprites", "key": "enemy_vine_shambler", "w": 220, "h": 230, "mirror": False},
            {"dir": "sprites", "key": "enemy_fogmog",        "w": 210, "h": 210, "mirror": False},
            {"dir": "sprites", "key": "enemy_mawler",        "w": 230, "h": 230, "mirror": False},
        ],
    },
    {
        "sheet": "exp_sprites_2",
        "cols": 3,
        "rows": 2,
        "chroma": "magenta",
        "items": [
            {"dir": "sprites", "key": "enemy_crab_spider",     "w": 210, "h": 200, "mirror": False},
            {"dir": "sprites", "key": "enemy_seapunk",         "w": 215, "h": 225, "mirror": False},
            {"dir": "sprites", "key": "enemy_byrdonis",        "w": 250, "h": 260, "mirror": False},
            {"dir": "sprites", "key": "enemy_coral_swarm",     "w": 240, "h": 240, "mirror": False},
            {"dir": "sprites", "key": "enemy_kin_follower",    "w": 195, "h": 215, "mirror": False},
            {"dir": "sprites", "key": "enemy_boss_kin_priest", "w": 260, "h": 280, "mirror": False},
        ],
    },
    {
        "sheet": "exp_boss_crests_2x2",
        "cols": 2,
        "rows": 2,
        "chroma": "magenta_strict",
        "auto_row_split": True,
        "items": [
            {"dir": "sprites", "key": "enemy_boss_ceremonial_beast", "w": 300, "h": 290, "mirror": False, "bottom": True},
            {"dir": "sprites", "key": "enemy_boss_waterfall_giant",  "w": 300, "h": 290, "mirror": False, "bottom": True},
            {"dir": "ui",      "key": "char_btn_necrobinder",        "w": 128, "h": 128, "mirror": False, "bottom": False},
            {"dir": "ui",      "key": "char_btn_regent",             "w": 128, "h": 128, "mirror": False, "bottom": False},
        ],
    },
]

EXP_EVENTS = [
    "event_brain_leech",
    "event_tea_master",
    "event_room_full_of_cheese",
    "event_byrdonis_nest",
    "event_aroma_of_chaos",
    "event_tablet_of_truth",
]

EXP_RELICS_01 = [
    "relic_bound_phylactery",
    "relic_crown_of_stars",
    "relic_bag_of_preparation",
    "relic_blood_vial",
    "relic_bronze_scales",
    "relic_amethyst_aubergine",
    "relic_centennial_puzzle",
    "relic_bone_flute",
    "relic_fencing_manual",
    "relic_book_repair_knife",
    "relic_beating_remnant",
    "relic_lunar_pastry",
]

EXP_RELICS_POWERS_02 = [
    ("relics", "relic_art_of_war",     64),
    ("relics", "relic_chosen_cheese",  64),
    ("relics", "relic_big_mushroom",   64),
    ("powers", "power_doom",           48),
    ("powers", "power_thorns",         48),
    ("powers", "power_plow",           48),
    ("powers", "power_ringing",        48),
    ("powers", "power_steam_eruption", 48),
    ("powers", "power_reanimate",      48),
    ("powers", "power_child_of_stars", 48),
    ("powers", "power_seeking_edge",   48),
]

EXP_MAP_BOSSES = [
    "map_boss_ceremonial_beast",
    "map_boss_kin_priest",
    "map_boss_waterfall_giant",
]

EXP_CARD_SHEETS = [
    ("exp_cards_01", [
        "art_strike_n", "art_defend_n", "art_bodyguard", "art_unleash",
        "art_soul", "art_blight_strike", "art_defile", "art_pull_aggro",
        "art_grave_ward", "art_reap_doom", "art_bone_shards", "art_legion_of_bone",
    ]),
    ("exp_cards_02", [
        "art_glimpse_beyond", "art_no_escape", "art_banshee_cry", "art_end_of_days",
        "art_reanimate", "art_soul_storm", "art_strike_reg", "art_defend_reg",
        "art_venerate", "art_falling_star", "art_sovereign_blade", "art_glow",
    ]),
    ("exp_cards_03", [
        "art_solar_strike", "art_gather_light", "art_star_forge", "art_astral_pulse",
        "art_reflect", "art_summon_forth", "art_comet", "art_royal_gamble",
        "art_child_of_stars", "art_seeking_edge", "art_conqueror", "art_big_bang",
    ]),
]


def cmd_ensure_expansion_fallbacks() -> None:
    """Create crisp dark-fantasy stylized artwork ONLY for any missing expansion assets."""
    ensure_dirs()
    from expansion_art_fallback import (
        render_card_art,
        render_char_crest,
        render_event_scene,
        render_map_boss_icon,
        render_monster_sprite,
        render_power_icon,
        render_relic_icon,
    )
    mat_card_path = RAW_DIR / "ui_materials_card.png"
    bg_ev_path = RES_IMAGES / "bg" / "bg_event.png"
    tex_card = mat_card_path if mat_card_path.exists() else None
    bg_ev = bg_ev_path if bg_ev_path.exists() else None

    created = 0
    for spec in EXP_SPRITE_SHEETS:
        for item in spec["items"]:
            dst = RES_IMAGES / item["dir"] / f"{item['key']}.png"
            if dst.exists():
                continue
            if item["key"] == "char_btn_necrobinder":
                im = render_char_crest(RES_IMAGES / "sprites" / "hero_necrobinder.png", (152, 92, 224), item["w"], item["h"])
            elif item["key"] == "char_btn_regent":
                im = render_char_crest(RES_IMAGES / "sprites" / "hero_regent.png", (76, 178, 245), item["w"], item["h"])
            else:
                im = render_monster_sprite(item["key"], item["w"], item["h"])
            im.save(dst, "PNG")
            created += 1

    for ev in EXP_EVENTS:
        dst = RES_IMAGES / "events" / f"{ev}.png"
        if not dst.exists():
            render_event_scene(ev, bg_ev, 360, 360).save(dst, "PNG")
            created += 1

    for rel in EXP_RELICS_01:
        dst = RES_IMAGES / "relics" / f"{rel}.png"
        if not dst.exists():
            render_relic_icon(rel, 64, 64).save(dst, "PNG")
            created += 1

    for sub, key, dim in EXP_RELICS_POWERS_02:
        dst = RES_IMAGES / sub / f"{key}.png"
        if not dst.exists():
            if sub == "relics":
                render_relic_icon(key, dim, dim).save(dst, "PNG")
            else:
                render_power_icon(key, dim, dim).save(dst, "PNG")
            created += 1

    for mp in EXP_MAP_BOSSES:
        dst = RES_IMAGES / "map" / f"{mp}.png"
        if not dst.exists():
            render_map_boss_icon(mp, 128, 128).save(dst, "PNG")
            created += 1

    for _, arts in EXP_CARD_SHEETS:
        for art in arts:
            dst = RES_IMAGES / "cards" / f"{art}.png"
            if not dst.exists():
                render_card_art(art, tex_card, 200, 140).save(dst, "PNG")
                created += 1

    if created > 0:
        print(f"[ensure-expansion-fallbacks] Generated {created} stylized dark-fantasy fallback files for missing expansion assets.")


def cmd_make_expansion_qa() -> None:
    ensure_dirs()
    bg_combat = Image.open(RES_IMAGES / "bg" / "bg_combat.png").convert("RGBA")

    # 1. Expansion sprites QA
    sp_qa = fit_cover(bg_combat, 1440, 900)
    sp_keys = []
    for spec in EXP_SPRITE_SHEETS:
        for item in spec["items"]:
            if item["dir"] == "sprites":
                sp_keys.append(item["key"])
    for idx, k in enumerate(sp_keys):
        p = RES_IMAGES / "sprites" / f"{k}.png"
        if not p.exists():
            continue
        col = idx % 5
        row = idx // 5
        im = fit_contain_rgba(Image.open(p), 240, 265, align_bottom=True)
        sp_qa.paste(im, (60 + col * 265, 35 + row * 285), im)
    sp_qa.convert("RGB").save(QA_DIR / "qa_expansion_sprites.png", "PNG")

    # 2. Expansion relics + powers + crests + map bosses QA
    ic_qa = Image.new("RGBA", (1280, 680), (22, 24, 34, 255))
    icon_paths = (
        [RES_IMAGES / "relics" / f"{k}.png" for k in EXP_RELICS_01]
        + [RES_IMAGES / sub / f"{k}.png" for sub, k, _ in EXP_RELICS_POWERS_02]
        + [RES_IMAGES / "ui" / "char_btn_necrobinder.png", RES_IMAGES / "ui" / "char_btn_regent.png"]
    )
    for idx, ip in enumerate(icon_paths):
        if not ip.exists():
            continue
        col = idx % 9
        row = idx // 9
        ic = fit_contain_rgba(Image.open(ip), 96, 96)
        ic_qa.paste(ic, (46 + col * 134, 34 + row * 134), ic)
    for idx, ev in enumerate(EXP_EVENTS):
        ep = RES_IMAGES / "events" / f"{ev}.png"
        if ep.exists():
            im = Image.open(ep).convert("RGBA").resize((160, 160), Image.Resampling.LANCZOS)
            ic_qa.paste(im, (46 + idx * 198, 460), im)
    ic_qa.convert("RGB").save(QA_DIR / "qa_expansion_icons_events.png", "PNG")

    # 3. Expansion cards QA (36 cards in 6x6 grid)
    cards_qa = Image.new("RGB", (1320, 960), (14, 14, 18))
    all_arts = [a for _, lst in EXP_CARD_SHEETS for a in lst]
    for idx, art in enumerate(all_arts):
        cp = RES_IMAGES / "cards" / f"{art}.png"
        if not cp.exists():
            continue
        col = idx % 6
        row = idx // 6
        im = Image.open(cp).convert("RGB").resize((200, 140), Image.Resampling.LANCZOS)
        cards_qa.paste(im, (22 + col * 214, 22 + row * 154))
    cards_qa.save(QA_DIR / "qa_expansion_cards.png", "PNG")
    print(f"[make-expansion-qa] Saved expansion QA contact sheets in {QA_DIR}")


def cmd_apply_expansion(args: argparse.Namespace) -> None:
    ensure_dirs()
    cmd_compose_expansion_ui()
    brain = Path(args.brain_dir)

    for s_spec in EXP_SPRITE_SHEETS:
        hits = sorted(brain.glob(f"{s_spec['sheet']}_*.jpg"))
        if not hits:
            continue
        raw_im = Image.open(hits[-1]).convert("RGBA")
        if s_spec.get("auto_row_split") and s_spec["cols"] == 2 and s_spec["rows"] == 2:
            arr_bg = np.array(raw_im.convert("RGB"))
            is_bg = (arr_bg[:, :, 0] > 215) & (arr_bg[:, :, 1] < 45) & (arr_bg[:, :, 2] > 215)
            y0, y1 = int(raw_im.height * 0.44), int(raw_im.height * 0.72)
            split_y = y0 + int(np.argmin((~is_bg[y0:y1]).sum(axis=1)))
            x0, x1 = int(raw_im.width * 0.44), int(raw_im.width * 0.56)
            split_x = x0 + int(np.argmin((~is_bg[:, x0:x1]).sum(axis=0)))
            m = 8
            cells = [
                raw_im.crop((m, m, split_x, split_y)),
                raw_im.crop((split_x, m, raw_im.width - m, split_y)),
                raw_im.crop((m, split_y, split_x, raw_im.height - m)),
                raw_im.crop((split_x, split_y, raw_im.width - m, raw_im.height - m)),
            ]
        else:
            cells = split_grid_cells(raw_im, s_spec["cols"], s_spec["rows"], trim_frac=0.03)
        for idx, item in enumerate(s_spec["items"]):
            cell = ImageOps.mirror(cells[idx]) if item.get("mirror") else cells[idx]
            align_b = item.get("bottom", item["dir"] == "sprites")
            out = extract_chroma_object(cell, s_spec["chroma"], item["w"], item["h"], align_bottom=align_b, pad=4, inset_frac=0.012)
            out.save(RES_IMAGES / item["dir"] / f"{item['key']}.png", "PNG")
        print(f"Applied expansion sprites sheet: {s_spec['sheet']}")

    hits = sorted(brain.glob("exp_events_3x2_*.jpg"))
    if hits:
        cells = split_grid_cells(Image.open(hits[-1]).convert("RGBA"), 3, 2, trim_frac=0.03)
        for idx, name in enumerate(EXP_EVENTS):
            fit_cover(cells[idx], 360, 360).convert("RGB").save(RES_IMAGES / "events" / f"{name}.png", "PNG")
        print("Applied expansion events sheet: exp_events_3x2")

    hits = sorted(brain.glob("exp_relics_01_*.jpg"))
    if hits:
        cells = split_grid_cells(Image.open(hits[-1]).convert("RGBA"), 4, 3, trim_frac=0.035)
        for idx, name in enumerate(EXP_RELICS_01):
            out = extract_chroma_object(cells[idx], "magenta_strict", 64, 64, align_bottom=False, pad=3, inset_frac=0.015)
            out.save(RES_IMAGES / "relics" / f"{name}.png", "PNG")
        print("Applied expansion relics sheet: exp_relics_01")

    hits = sorted(brain.glob("exp_relics_powers_02_*.jpg"))
    if hits:
        cells = split_grid_cells(Image.open(hits[-1]).convert("RGBA"), 4, 3, trim_frac=0.035)
        for idx, (sub, name, dim) in enumerate(EXP_RELICS_POWERS_02):
            out = extract_chroma_object(cells[idx], "green", dim, dim, align_bottom=False, pad=2, inset_frac=0.015)
            out.save(RES_IMAGES / sub / f"{name}.png", "PNG")
        print("Applied expansion relics/powers sheet: exp_relics_powers_02")

    hits = sorted(brain.glob("exp_map_boss_3x1_*.jpg"))
    if hits:
        cells = split_grid_cells(Image.open(hits[-1]).convert("RGBA"), 3, 1, trim_frac=0.04)
        for idx, name in enumerate(EXP_MAP_BOSSES):
            out = extract_chroma_object(cells[idx], "white_ink", 128, 128, align_bottom=False, pad=3, inset_frac=0.02)
            oa = np.array(out)
            ink_mask = oa[:, :, 3] > 24
            oa[ink_mask, 0] = 30
            oa[ink_mask, 1] = 20
            oa[ink_mask, 2] = 14
            oa[ink_mask, 3] = np.clip(oa[ink_mask, 3].astype(np.float32) * 2.1, 0, 255).astype(np.uint8)
            Image.fromarray(oa, "RGBA").save(RES_IMAGES / "map" / f"{name}.png", "PNG")
        print("Applied expansion boss map icons: exp_map_boss_3x1")

    for sheet_name, arts in EXP_CARD_SHEETS:
        hits = sorted(brain.glob(f"{sheet_name}_*.jpg"))
        if not hits:
            continue
        cells = split_grid_cells(Image.open(hits[-1]).convert("RGBA"), 4, 3, trim_frac=0.035)
        for idx, art in enumerate(arts):
            fit_cover(cells[idx], 200, 140).convert("RGB").save(RES_IMAGES / "cards" / f"{art}.png", "PNG")
        print(f"Applied expansion cards sheet: {sheet_name}")

    cmd_ensure_expansion_fallbacks()
    cmd_sync_aliases()
    cmd_make_expansion_qa()


def cmd_make_qa() -> None:
    ensure_dirs()
    cmd_sync_aliases()

    bg_combat = Image.open(RES_IMAGES / "bg" / "bg_combat.png").convert("RGBA")

    # 1. QA Sprites on actual combat background (heroes + all 16 unique monsters)
    sprites_qa = fit_cover(bg_combat, 1440, 900)
    sprite_files = sorted(
        p for p in (RES_IMAGES / "sprites").glob("*.png")
        if p.stem not in SPRITE_ALIASES
    )
    for idx, sp in enumerate(sprite_files):
        col = idx % 6
        row = idx // 6
        im = fit_contain_rgba(Image.open(sp), 210, 260, align_bottom=True)
        sprites_qa.paste(im, (45 + col * 230, 30 + row * 290), im)
    sprites_qa.convert("RGB").save(QA_DIR / "qa_sprites_on_dark.png", "PNG")

    # 2. QA Relics (20) + Potions (10) + Powers (35) + Intents (9) + UI icons (9) on dark backdrop
    icons_qa = Image.new("RGBA", (1440, 1080), (22, 24, 34, 255))
    all_groups = (
        sorted((RES_IMAGES / "relics").glob("*.png"))
        + sorted((RES_IMAGES / "potions").glob("*.png"))
        + sorted((RES_IMAGES / "intents").glob("*.png"))
        + sorted((RES_IMAGES / "powers").glob("*.png"))
        + [RES_IMAGES / "ui" / f"{k}.png" for k in ("chest_closed", "chest_open", "char_btn_ironclad", "char_btn_silent", "ui_heart", "ui_gold", "ui_block", "pile_draw", "pile_discard", "pile_exhaust")]
    )
    cols = 12
    for idx, ip in enumerate(all_groups):
        if not ip.exists():
            continue
        col = idx % cols
        row = idx // cols
        ic = fit_contain_rgba(Image.open(ip), 96, 96)
        icons_qa.paste(ic, (36 + col * 116, 28 + row * 124), ic)
    icons_qa.convert("RGB").save(QA_DIR / "qa_icons_on_dark.png", "PNG")

    # 3. QA Map icons on actual bg_map parchment
    map_qa = fit_cover(Image.open(RES_IMAGES / "bg" / "bg_map.png"), 1280, 720)
    map_list = [p for p in sorted((RES_IMAGES / "map").glob("*.png")) if p.stem not in MAP_ALIASES]
    for idx, mp in enumerate(map_list):
        col = idx % 6
        row = idx // 6
        ic = fit_contain_rgba(Image.open(mp), 110, 110)
        map_qa.paste(ic, (250 + col * 135, 180 + row * 180), ic)
    map_qa.convert("RGB").save(QA_DIR / "qa_map_icons_on_parchment.png", "PNG")

    # 4. QA Cards contact sheets (all 93 unique card arts in 2 crisp sheets)
    cards_data = json.load(open(RES_DATA / "cards.json", encoding="utf-8"))
    seen = set()
    uniq_arts = []
    for c in cards_data:
        a = c.get("art", "")
        if a and a not in seen:
            seen.add(a)
            uniq_arts.append(a)
    for half_idx, chunk in enumerate((uniq_arts[:48], uniq_arts[48:]), start=1):
        canvas = Image.new("RGB", (1600, 920), (14, 14, 18))
        for idx, art in enumerate(chunk):
            p = RES_IMAGES / "cards" / f"{art}.png"
            if not p.exists():
                continue
            col = idx % 8
            row = idx // 8
            im = Image.open(p).convert("RGB").resize((190, 133), Image.Resampling.LANCZOS)
            canvas.paste(im, (16 + col * 198, 22 + row * 148))
        canvas.save(QA_DIR / f"qa_cards_grid_{half_idx}.png", "PNG")

    # 5. QA 6 Composited Card Mockups (Ironclad & Silent Attack/Skill/Power)
    mock_specs = [
        ("art_bash", "card_frame_attack", "rim_attack_common", "banner_common", "cost_orb"),
        ("art_shrug_it_off", "card_frame_skill", "rim_skill_uncommon", "banner_uncommon", "cost_orb"),
        ("art_demon_form", "card_frame_power", "rim_power_rare", "banner_rare", "cost_orb"),
        ("art_glass_knife", "card_frame_silent_attack", "rim_attack_rare", "banner_rare", "cost_orb_silent"),
        ("art_backflip", "card_frame_silent_skill", "rim_skill_common", "banner_common", "cost_orb_silent"),
        ("art_after_image", "card_frame_silent_power", "rim_power_rare", "banner_rare", "cost_orb_silent"),
    ]
    comp_qa = Image.new("RGBA", (1560, 400), (22, 24, 34, 255))
    for idx, (art, frm, rim, ban, orb) in enumerate(mock_specs):
        card = Image.new("RGBA", (240, 330), (0, 0, 0, 0))
        a_im = Image.open(RES_IMAGES / "cards" / f"{art}.png").convert("RGBA")
        f_im = Image.open(RES_IMAGES / "cards" / f"{frm}.png").convert("RGBA")
        r_im = Image.open(RES_IMAGES / "cards" / f"{rim}.png").convert("RGBA")
        b_im = Image.open(RES_IMAGES / "cards" / f"{ban}.png").convert("RGBA")
        o_im = Image.open(RES_IMAGES / "cards" / f"{orb}.png").convert("RGBA")
        card.paste(a_im, (20, 49), a_im)
        card.paste(f_im, (0, 0), f_im)
        card.paste(r_im, (0, 0), r_im)
        card.paste(b_im, (0, 4), b_im)
        card.paste(o_im, (-5, -3), o_im)
        comp_qa.paste(card, (30 + idx * 254, 35), card)
    comp_qa.convert("RGB").save(QA_DIR / "qa_cards_composited.png", "PNG")
    print(f"[make-qa] Generated QA contact sheets in {QA_DIR}")


def cmd_apply_wave(args: argparse.Namespace) -> None:
    ensure_dirs()
    brain = Path(args.brain_dir)
    compact = json.load(open(RAW_ROOT / "compact_manifest.json", encoding="utf-8"))

    if args.wave == "wave_a":
        # 1. bg_campfire & shop_rug
        bg_c = sorted(brain.glob("bg_campfire_remaster_*.jpg"))
        if bg_c:
            fit_cover(Image.open(bg_c[-1]), 1280, 720).convert("RGB").save(RES_IMAGES / "bg" / "bg_campfire.png", "PNG")
        rug_c = sorted(brain.glob("ui_shop_rug_remaster_*.jpg"))
        if rug_c:
            fit_cover(Image.open(rug_c[-1]), 980, 520).convert("RGB").save(RES_IMAGES / "ui" / "shop_rug.png", "PNG")

        # 2. Remaining 3 events
        ev_c = sorted(brain.glob("events_rem_2x2_*.jpg"))
        if ev_c:
            ev_cells = split_grid_cells(Image.open(ev_c[-1]).convert("RGBA"), 2, 2, trim_frac=0.03)
            for idx, name in enumerate(compact["events_rem"]["items"]):
                fit_cover(ev_cells[idx], 360, 360).convert("RGB").save(RES_IMAGES / "events" / f"{name}.png", "PNG")

        # 3. Chests & char crests
        cc_c = sorted(brain.glob("ui_chests_crests_2x2_*.jpg"))
        if cc_c:
            cc_cells = split_grid_cells(Image.open(cc_c[-1]).convert("RGBA"), 2, 2, trim_frac=0.03)
            for idx, (name, tw, th) in enumerate([
                ("chest_closed", 220, 180),
                ("chest_open", 220, 180),
                ("char_btn_ironclad", 128, 128),
                ("char_btn_silent", 128, 128),
            ]):
                out = extract_chroma_object(cc_cells[idx], "magenta", tw, th, align_bottom=False, pad=6, inset_frac=0.015)
                out.save(RES_IMAGES / "ui" / f"{name}.png", "PNG")

        # 4. 18 sprites
        for s_spec in compact["sprites"]:
            hits = sorted(brain.glob(f"{s_spec['sheet']}_*.jpg"))
            if not hits:
                continue
            raw_im = Image.open(hits[-1]).convert("RGBA")
            cells = split_grid_cells(raw_im, s_spec["cols"], s_spec["rows"], trim_frac=0.03)
            for idx, item in enumerate(s_spec["items"]):
                cell = cells[idx]
                if item["key"] == "hero_ironclad":
                    cell = ImageOps.mirror(cell)
                out = extract_chroma_object(cell, s_spec["chroma"], item["width"], item["height"], align_bottom=True, pad=4, inset_frac=0.012)
                out.save(RES_IMAGES / "sprites" / f"{item['key']}.png", "PNG")
                print(f"Extracted sprite: {item['key']} ({item['width']}x{item['height']})")

    elif args.wave == "wave_b":
        full_manifest = json.load(open(MANIFEST_PATH, encoding="utf-8"))
        # Relics (64x64)
        for r_spec in compact["relics"]:
            hits = sorted(brain.glob(f"{r_spec['sheet']}_*.jpg"))
            if not hits:
                continue
            rim = Image.open(hits[-1]).convert("RGBA")
            if r_spec["sheet"] == "relics_compact_02":
                # Trim bottom pure-magenta strip outside drawn 4x2 grid
                rarr = np.array(rim, dtype=np.float32)
                non_mag = ~((rarr[..., 0] > 180) & (rarr[..., 2] > 180) & (rarr[..., 1] < 80))
                row_has_ink = np.where(np.any(non_mag, axis=1))[0]
                if len(row_has_ink) > 0:
                    rim = rim.crop((0, int(row_has_ink[0]), rim.width, int(row_has_ink[-1]) + 1))
            cells = split_grid_cells(rim, r_spec["cols"], r_spec["rows"], trim_frac=0.035)
            for idx, item in enumerate(r_spec["items"]):
                out = extract_chroma_object(cells[idx], r_spec["chroma"], 64, 64, align_bottom=False, pad=3, inset_frac=0.015)
                out.save(RES_IMAGES / "relics" / f"{item['icon']}.png", "PNG")
            print(f"Extracted {len(r_spec['items'])} relics from {r_spec['sheet']}")

        # Potions (64x64)
        for p_spec in full_manifest["potions"]:
            hits = sorted(brain.glob(f"{p_spec['sheet']}_*.jpg"))
            if not hits:
                continue
            cells = split_grid_cells(Image.open(hits[-1]).convert("RGBA"), p_spec["cols"], p_spec["rows"], trim_frac=0.035)
            for idx, item in enumerate(p_spec["items"]):
                out = extract_chroma_object(cells[idx], p_spec["chroma"], 64, 64, align_bottom=False, pad=3, inset_frac=0.015)
                out.save(RES_IMAGES / "potions" / f"{item['icon']}.png", "PNG")
            print(f"Extracted {len(p_spec['items'])} potions from {p_spec['sheet']}")

        # Powers (48x48)
        for pw_spec in compact["powers"]:
            hits = sorted(brain.glob(f"{pw_spec['sheet']}_*.jpg"))
            if not hits:
                continue
            cells = split_grid_cells(Image.open(hits[-1]).convert("RGBA"), pw_spec["cols"], pw_spec["rows"], trim_frac=0.035)
            for idx, icon_name in enumerate(pw_spec["items"]):
                chroma_mode = "magenta_strict" if icon_name == "power_dark_embrace" else pw_spec["chroma"]
                out = extract_chroma_object(cells[idx], chroma_mode, 48, 48, align_bottom=False, pad=2, inset_frac=0.015)
                out.save(RES_IMAGES / "powers" / f"{icon_name}.png", "PNG")
            print(f"Extracted {len(pw_spec['items'])} powers from {pw_spec['sheet']}")

        # Intents (64x64)
        in_spec = full_manifest["intents"]
        hits = sorted(brain.glob(f"{in_spec['sheet']}_*.jpg"))
        if hits:
            cells = split_grid_cells(Image.open(hits[-1]).convert("RGBA"), in_spec["cols"], in_spec["rows"], trim_frac=0.035)
            for idx, name in enumerate(in_spec["items"]):
                out = extract_chroma_object(cells[idx], in_spec["chroma"], 64, 64, align_bottom=False, pad=3, inset_frac=0.015)
                out.save(RES_IMAGES / "intents" / f"{name}.png", "PNG")
            print(f"Extracted {len(in_spec['items'])} intents")

        # Map ink icons (normal 72x72, boss 128x128)
        mp_spec = full_manifest["map_icons"]
        hits = sorted(brain.glob(f"{mp_spec['sheet']}_*.jpg"))
        if hits:
            cells = split_grid_cells(Image.open(hits[-1]).convert("RGBA"), mp_spec["cols"], mp_spec["rows"], trim_frac=0.04)
            for idx, name in enumerate(mp_spec["items"]):
                dim = 128 if "boss" in name else 72
                out = extract_chroma_object(cells[idx], "white_ink", dim, dim, align_bottom=False, pad=3, inset_frac=0.02)
                out.save(RES_IMAGES / "map" / f"{name}.png", "PNG")
            print(f"Extracted {len(mp_spec['items'])} map icons")

    elif args.wave == "wave_c":
        for c_spec in compact["cards"]:
            hits = sorted(brain.glob(f"{c_spec['sheet']}_*.jpg"))
            if not hits:
                continue
            cells = split_grid_cells(Image.open(hits[-1]).convert("RGBA"), c_spec["cols"], c_spec["rows"], trim_frac=0.035)
            for idx, item in enumerate(c_spec["items"]):
                out = fit_cover(cells[idx], 200, 140).convert("RGB")
                out.save(RES_IMAGES / "cards" / f"{item['art']}.png", "PNG")
            print(f"Sliced {len(c_spec['items'])} cards from {c_spec['sheet']}")

    cmd_sync_aliases()
    cmd_make_qa()


EXP2_UI_STAR_ITEMS = [
    ("ui",    "ui_star_orb_bg",     96, 96, 4),
    ("ui",    "ui_star_orb_swirl",  96, 96, 4),
    ("cards", "cost_star_orb",      48, 48, 2),
    ("cards", "cost_orb_colorless", 62, 62, 3),
]

EXP2_MONSTER_SHEETS = [
    {
        "sheet": "exp2_monsters_classic_3x2",
        "cols": 3,
        "rows": 2,
        "chroma": "green",
        "items": [
            {"key": "enemy_blue_slaver",    "w": 215, "h": 230, "bottom": True},
            {"key": "enemy_red_slaver",     "w": 225, "h": 230, "bottom": True},
            {"key": "enemy_mad_gremlin",    "w": 175, "h": 185, "bottom": True},
            {"key": "enemy_sneaky_gremlin", "w": 165, "h": 175, "bottom": True},
            {"key": "enemy_shield_gremlin", "w": 175, "h": 185, "bottom": True},
            {"key": "enemy_gremlin_wizard", "w": 180, "h": 195, "bottom": True},
        ],
    },
    {
        "sheet": "exp2_monsters_sts2_3x2",
        "cols": 3,
        "rows": 2,
        "chroma": "magenta_strict",
        "items": [
            {"key": "enemy_snapping_jaxfruit", "w": 215, "h": 225, "bottom": True},
            {"key": "enemy_shrinker_beetle",   "w": 215, "h": 210, "bottom": True},
            {"key": "enemy_cubex_construct",   "w": 210, "h": 210, "bottom": False},
            {"key": "enemy_fossil_stalker",    "w": 220, "h": 210, "bottom": True},
            {"key": "enemy_bygone_effigy",     "w": 275, "h": 280, "bottom": True},
            {"key": "enemy_terror_eel",        "w": 270, "h": 265, "bottom": True},
        ],
    },
]

EXP2_CARD_SHEETS = [
    ("exp2_cards_01", [
        "art_scourge", "art_siphon_soul", "art_bone_wall", "art_hex_bolt",
        "art_grave_dig", "art_rattle_strike", "art_osty_guard", "art_severance",
        "art_dirge", "art_death_knell", "art_dread_aura", "art_bone_armor",
    ]),
    ("exp2_cards_02", [
        "art_soul_harvest", "art_wither_curse", "art_crypt_pact", "art_seance",
        "art_haunt", "art_eradicate", "art_lich_form", "art_judgment_day",
        "art_terror", "art_caltrops", "art_malaise", "art_alchemize",
    ]),
    ("exp2_cards_03", [
        "art_hidden_cache", "art_starlight_slash", "art_royal_guard", "art_cosmic_lance",
        "art_gleam", "art_polish_blade", "art_stardust_dart", "art_furnace",
        "art_radiate", "art_monologue", "art_astral_aegis", "art_nebula_surge",
    ]),
    ("exp2_cards_04", [
        "art_meteor_shower", "art_crown_decree", "art_orbit_strike", "art_genesis",
        "art_supernova", "art_celestial_anvil", "art_star_emperor", "art_eclipse_blade",
        "art_flash_of_steel", "art_finesse", "art_good_instincts", "art_swift_strike",
    ]),
    ("exp2_cards_05", [
        "art_blind", "art_trip", "art_dramatic_entrance", "art_dark_shackles",
        "art_panacea", "art_bandage_up", "art_apotheosis", "art_master_of_strategy",
        "art_hand_of_greed", "art_sadistic_nature", "art_mind_blast", "art_discovery",
    ]),
]


def cmd_make_expansion2_qa() -> None:
    QA_DIR.mkdir(parents=True, exist_ok=True)
    # 1. Monsters + Star UI + Colorless frames
    items_qa = []
    for sub, name, _, _, _ in EXP2_UI_STAR_ITEMS:
        p = RES_IMAGES / sub / f"{name}.png"
        if p.exists():
            items_qa.append((name, Image.open(p).convert("RGBA")))
    for ctype in ("attack", "skill", "power"):
        p = RES_IMAGES / "cards" / f"card_frame_colorless_{ctype}.png"
        if p.exists():
            items_qa.append((f"frame_{ctype}", Image.open(p).convert("RGBA")))
    for spec in EXP2_MONSTER_SHEETS:
        for item in spec["items"]:
            p = RES_IMAGES / "sprites" / f"{item['key']}.png"
            if p.exists():
                items_qa.append((item["key"], Image.open(p).convert("RGBA")))

    cols, cw, ch = 5, 220, 220
    rows = max(1, (len(items_qa) + cols - 1) // cols)
    sheet = Image.new("RGB", (cols * cw, rows * ch), (28, 32, 42))
    draw = ImageDraw.Draw(sheet)
    for idx, (label, im) in enumerate(items_qa):
        r, c = divmod(idx, cols)
        ox, oy = c * cw, r * ch
        draw.rectangle([ox + 2, oy + 2, ox + cw - 3, oy + ch - 3], outline=(70, 78, 96))
        scale = min((cw - 24) / max(1, im.width), (ch - 36) / max(1, im.height))
        rw, rh = max(1, int(im.width * scale)), max(1, int(im.height * scale))
        rim = im.resize((rw, rh), Image.Resampling.LANCZOS)
        sheet.paste(rim, (ox + (cw - rw) // 2, oy + (ch - 20 - rh) // 2), rim)
        arr = np.array(im)
        cov = float((arr[..., 3] > 20).mean()) * 100.0 if im.mode == "RGBA" else 100.0
        draw.text((ox + 8, oy + ch - 18), f"{label[:20]} ({cov:.0f}%)", fill=(225, 230, 240))
    sheet.save(QA_DIR / "qa_exp2_monsters_ui.png", "PNG")

    # 2. All 60 Expansion2 Card Arts
    card_arts = [art for _, arts in EXP2_CARD_SHEETS for art in arts]
    ccols, cell_w, cell_h = 10, 148, 118
    crows = max(1, (len(card_arts) + ccols - 1) // ccols)
    csheet = Image.new("RGB", (ccols * cell_w, crows * cell_h), (24, 24, 30))
    cdraw = ImageDraw.Draw(csheet)
    for idx, art in enumerate(card_arts):
        r, c = divmod(idx, ccols)
        ox, oy = c * cell_w, r * cell_h
        p = RES_IMAGES / "cards" / f"{art}.png"
        if p.exists():
            im = Image.open(p).convert("RGB").resize((136, 95), Image.Resampling.LANCZOS)
            csheet.paste(im, (ox + 6, oy + 4))
        cdraw.text((ox + 6, oy + 101), art[4:22], fill=(215, 220, 232))
    csheet.save(QA_DIR / "qa_exp2_cards.png", "PNG")
    print(f"[make-expansion2-qa] Saved qa_exp2_monsters_ui.png and qa_exp2_cards.png in {QA_DIR}")


def cmd_apply_expansion2(args: argparse.Namespace) -> None:
    ensure_dirs()
    brain = Path(args.brain_dir)

    cmd_compose_colorless_ui()

    # 1. Star HUD orbs + star cost badge + colorless cost orb (2x2 magenta_strict)
    hits = sorted(brain.glob("ui_star_pack_2x2_*.jpg"))
    if hits:
        cells = split_grid_cells(Image.open(hits[-1]).convert("RGBA"), 2, 2, trim_frac=0.035)
        for idx, (sub, name, tw, th, pad) in enumerate(EXP2_UI_STAR_ITEMS):
            out = extract_chroma_object(cells[idx], "magenta_strict", tw, th, align_bottom=False, pad=pad, inset_frac=0.015)
            out.save(RES_IMAGES / sub / f"{name}.png", "PNG")
            cov = float((np.array(out)[..., 3] > 20).mean()) * 100.0
            print(f"[apply-expansion2] {name}: {tw}x{th}, alpha={cov:.1f}%")

    # 2. 12 new Act 1 monsters / elites
    for spec in EXP2_MONSTER_SHEETS:
        hits = sorted(brain.glob(f"{spec['sheet']}_*.jpg"))
        if not hits:
            print(f"[apply-expansion2] MISSING {spec['sheet']}")
            continue
        cells = split_grid_cells(Image.open(hits[-1]).convert("RGBA"), spec["cols"], spec["rows"], trim_frac=0.03)
        for idx, item in enumerate(spec["items"]):
            out = extract_chroma_object(
                cells[idx],
                spec["chroma"],
                item["w"],
                item["h"],
                align_bottom=item["bottom"],
                pad=4,
                inset_frac=0.012,
            )
            out.save(RES_IMAGES / "sprites" / f"{item['key']}.png", "PNG")
            cov = float((np.array(out)[..., 3] > 20).mean()) * 100.0
            print(f"[apply-expansion2] {item['key']}: {item['w']}x{item['h']}, alpha={cov:.1f}%")

    # 3. 60 new card arts (200x140 RGB)
    for sheet_name, arts in EXP2_CARD_SHEETS:
        hits = sorted(brain.glob(f"{sheet_name}_*.jpg"))
        if not hits:
            print(f"[apply-expansion2] MISSING {sheet_name}")
            continue
        cells = split_grid_cells(Image.open(hits[-1]).convert("RGBA"), 4, 3, trim_frac=0.035)
        for idx, art in enumerate(arts):
            fit_cover(cells[idx], 200, 140).convert("RGB").save(RES_IMAGES / "cards" / f"{art}.png", "PNG")
        print(f"[apply-expansion2] Sliced {len(arts)} card arts from {sheet_name}")

    cmd_make_expansion2_qa()


def main() -> None:
    parser = argparse.ArgumentParser()
    sub = parser.add_subparsers(dest="cmd", required=True)
    sub.add_parser("backup")
    sub.add_parser("prep-refs")
    sub.add_parser("prep-compact-refs")
    sub.add_parser("sync-aliases")
    sub.add_parser("compose-ui")
    sub.add_parser("compose-expansion-ui")
    sub.add_parser("compose-colorless-ui")
    sub.add_parser("ensure-expansion-fallbacks")
    sub.add_parser("make-qa")
    sub.add_parser("make-expansion-qa")
    sub.add_parser("make-expansion2-qa")

    p_wave = sub.add_parser("apply-wave")
    p_wave.add_argument("--wave", choices=["wave_a", "wave_b", "wave_c"], required=True)
    p_wave.add_argument("--brain-dir", required=True)

    p_exp = sub.add_parser("apply-expansion")
    p_exp.add_argument("--brain-dir", required=True)

    p_exp2 = sub.add_parser("apply-expansion2")
    p_exp2.add_argument("--brain-dir", required=True)

    p_cut = sub.add_parser("cutout-sprite")
    p_cut.add_argument("--input", required=True)
    p_cut.add_argument("--output", required=True)
    p_cut.add_argument("--chroma", choices=["green", "magenta", "white_ink"], required=True)
    p_cut.add_argument("--width", type=int, required=True)
    p_cut.add_argument("--height", type=int, required=True)
    p_cut.add_argument("--pad", type=int, default=4)
    p_cut.add_argument("--bottom", action="store_true")

    p_slice = sub.add_parser("slice-grid")
    p_slice.add_argument("--input", required=True)
    p_slice.add_argument("--out-dir", required=True)
    p_slice.add_argument("--names", required=True)
    p_slice.add_argument("--cols", type=int, required=True)
    p_slice.add_argument("--rows", type=int, required=True)
    p_slice.add_argument("--chroma", choices=["opaque", "green", "magenta", "white_ink"], required=True)
    p_slice.add_argument("--width", type=int, required=True)
    p_slice.add_argument("--height", type=int, required=True)
    p_slice.add_argument("--pad", type=int, default=4)
    p_slice.add_argument("--trim", type=float, default=0.035)
    p_slice.add_argument("--bottom", action="store_true")

    args = parser.parse_args()
    if args.cmd == "backup":
        cmd_backup()
    elif args.cmd == "prep-refs":
        cmd_prep_refs()
    elif args.cmd == "prep-compact-refs":
        cmd_prep_compact_refs()
    elif args.cmd == "cutout-sprite":
        cmd_cutout_sprite(args)
    elif args.cmd == "slice-grid":
        cmd_slice_grid(args)
    elif args.cmd == "sync-aliases":
        cmd_sync_aliases()
    elif args.cmd == "compose-ui":
        cmd_compose_ui()
    elif args.cmd == "compose-expansion-ui":
        cmd_compose_expansion_ui()
    elif args.cmd == "compose-colorless-ui":
        cmd_compose_colorless_ui()
    elif args.cmd == "ensure-expansion-fallbacks":
        cmd_ensure_expansion_fallbacks()
    elif args.cmd == "make-qa":
        cmd_make_qa()
    elif args.cmd == "make-expansion-qa":
        cmd_make_expansion_qa()
    elif args.cmd == "make-expansion2-qa":
        cmd_make_expansion2_qa()
    elif args.cmd == "apply-wave":
        cmd_apply_wave(args)
    elif args.cmd == "apply-expansion":
        cmd_apply_expansion(args)
    elif args.cmd == "apply-expansion2":
        cmd_apply_expansion2(args)


if __name__ == "__main__":
    main()
