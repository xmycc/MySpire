#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
STS2 Nano Banana Art Slicer, Chroma-Key Cleaner, Map-Icon Builder & QA Sheet Generator.
Processes all generated Wave 1 Nano Banana sheets into game-ready PNG assets under
Resources/images/{sprites,ui,bg,cards,events,relics,map}/.
"""

import math
import sys
from collections import deque
from pathlib import Path
from typing import Dict, List, Optional, Tuple

import numpy as np
from PIL import Image, ImageDraw, ImageFilter

sys.stdout.reconfigure(encoding="utf-8")

ROOT = Path(r"E:\testspire2")
RES_IMAGES = ROOT / "Resources" / "images"
ARTIFACT_DIR = Path(r"C:\Users\XMY\.gemini\antigravity\brain\a09e3d22-7d29-45b0-8edf-34da117c72d2")
QA_OUT = ARTIFACT_DIR / "scratch" / "sts2_art_qa.png"


def fit_cover(img: Image.Image, target_w: int, target_h: int) -> Image.Image:
    src = img.convert("RGB")
    sw, sh = src.size
    scale = max(target_w / max(1, sw), target_h / max(1, sh))
    nw, nh = int(round(sw * scale)), int(round(sh * scale))
    resized = src.resize((nw, nh), Image.Resampling.LANCZOS)
    left = (nw - target_w) // 2
    top = (nh - target_h) // 2
    return resized.crop((left, top, left + target_w, top + target_h))


def fit_contain_rgba(img: Image.Image, box_w: int, box_h: int, pad: int = 4, align_bottom: bool = False) -> Image.Image:
    src = img.convert("RGBA")
    bbox = src.getbbox()
    if bbox:
        src = src.crop(bbox)
    sw, sh = src.size
    inner_w = max(4, box_w - pad * 2)
    inner_h = max(4, box_h - pad * 2)
    scale = min(inner_w / max(1, sw), inner_h / max(1, sh))
    nw = max(1, int(round(sw * scale)))
    nh = max(1, int(round(sh * scale)))
    resized = src.resize((nw, nh), Image.Resampling.LANCZOS)
    canvas = Image.new("RGBA", (box_w, box_h), (0, 0, 0, 0))
    dx = (box_w - nw) // 2
    dy = (box_h - pad - nh) if align_bottom else (box_h - nh) // 2
    canvas.paste(resized, (dx, dy), resized)
    return canvas


def is_green_mask(arr: np.ndarray, mode: str = "standard") -> np.ndarray:
    r = arr[..., 0].astype(np.float32)
    g = arr[..., 1].astype(np.float32)
    b = arr[..., 2].astype(np.float32)
    mx_rb = np.maximum(r, b)
    if mode == "tight":
        # Catch green anti-aliased strings/interiors aggressively
        return (g > 110.0) & (g - mx_rb > 32.0) & (g > r * 1.18) & (g > b * 1.18)
    if mode == "frame":
        return (g > 140.0) & (g - mx_rb > 55.0)
    return (g > 115.0) & (g - mx_rb > 42.0) & (g > r * 1.25) & (g > b * 1.25)


def remove_chroma_green(
    img: Image.Image,
    interior_key: bool = False,
    mode: str = "standard",
    despill: bool = True,
) -> Image.Image:
    rgba = np.array(img.convert("RGBA"), dtype=np.uint8)
    h, w, _ = rgba.shape
    green = is_green_mask(rgba, mode=mode)

    if interior_key:
        bg = green.copy()
    else:
        # Border flood-fill so green costumes/moss/leaves inside outlines remain intact
        bg = np.zeros((h, w), dtype=bool)
        q: deque = deque()
        for x in range(w):
            if green[0, x]:
                bg[0, x] = True
                q.append((0, x))
            if green[h - 1, x] and not bg[h - 1, x]:
                bg[h - 1, x] = True
                q.append((h - 1, x))
        for y in range(h):
            if green[y, 0] and not bg[y, 0]:
                bg[y, 0] = True
                q.append((y, 0))
            if green[y, w - 1] and not bg[y, w - 1]:
                bg[y, w - 1] = True
                q.append((y, w - 1))
        while q:
            cy, cx = q.popleft()
            for ny, nx in ((cy - 1, cx), (cy + 1, cx), (cy, cx - 1), (cy, cx + 1)):
                if 0 <= ny < h and 0 <= nx < w and not bg[ny, nx] and green[ny, nx]:
                    bg[ny, nx] = True
                    q.append((ny, nx))
        # Also remove pure neon chroma-key pockets trapped inside limbs/rings/rigging
        # without touching muted natural greens, moss, or emerald glows
        r_f = rgba[..., 0].astype(np.float32)
        g_f = rgba[..., 1].astype(np.float32)
        b_f = rgba[..., 2].astype(np.float32)
        neon_pocket = (g_f > 180.0) & (g_f - np.maximum(r_f, b_f) > 85.0) & (r_f < 130.0) & (b_f < 130.0)
        bg = bg | neon_pocket

    alpha = rgba[..., 3].copy()
    alpha[bg] = 0

    # Soften 1-px outer halo adjacent to removed background
    if despill:
        r = rgba[..., 0].astype(np.float32)
        g = rgba[..., 1].astype(np.float32)
        b = rgba[..., 2].astype(np.float32)
        mx_rb = np.maximum(r, b)
        # Identify edge pixels touching removed bg
        pad = np.pad(bg, 1, mode="constant", constant_values=True)
        near_bg = (
            pad[:-2, 1:-1] | pad[2:, 1:-1] | pad[1:-1, :-2] | pad[1:-1, 2:] |
            pad[:-2, :-2] | pad[:-2, 2:] | pad[2:, :-2] | pad[2:, 2:]
        ) & (~bg)
        spill = near_bg & (g > mx_rb + 12.0)
        if mode == "tight":
            # Also neutralize any remaining greenish tint on thin interior strands
            spill = (~bg) & (g > mx_rb + 18.0) & (g > 90.0)
        excess = np.maximum(0.0, g - mx_rb)
        g_new = np.where(spill, np.minimum(g, mx_rb + excess * 0.12), g)
        # Partially fade very green fringe pixels
        fringe = near_bg & (g - mx_rb > (26.0 if mode == "tight" else 36.0))
        a_new = np.where(fringe, (alpha * 0.35).astype(np.uint8), alpha)
        rgba[..., 1] = np.clip(g_new, 0, 255).astype(np.uint8)
        rgba[..., 3] = a_new
    else:
        rgba[..., 3] = alpha

    return Image.fromarray(rgba, "RGBA")


def punch_card_art_window(frame_rgba: Image.Image) -> Image.Image:
    """Flood-fill the flat dark art window inside a generated card frame to alpha=0."""
    arr = np.array(frame_rgba.convert("RGBA"), dtype=np.uint8)
    h, w, _ = arr.shape
    # Sample interior seed near center of upper art window (x=0.5, y=0.31)
    sy, sx = int(h * 0.31), int(w * 0.50)
    seed_rgb = arr[sy, sx, :3].astype(np.float32)
    rgb = arr[..., :3].astype(np.float32)
    diff = np.sqrt(np.sum((rgb - seed_rgb) ** 2, axis=-1))
    similar = (diff < 22.0) & (arr[..., 3] > 0)

    # Bound flood fill safely to upper art region (y: 0.08..0.58, x: 0.08..0.92)
    y0, y1 = int(h * 0.08), int(h * 0.58)
    x0, x1 = int(w * 0.08), int(w * 0.92)
    cut = np.zeros((h, w), dtype=bool)
    if similar[sy, sx]:
        q: deque = deque([(sy, sx)])
        cut[sy, sx] = True
        while q:
            cy, cx = q.popleft()
            for ny, nx in ((cy - 1, cx), (cy + 1, cx), (cy, cx - 1), (cy, cx + 1)):
                if y0 <= ny < y1 and x0 <= nx < x1 and not cut[ny, nx] and similar[ny, nx]:
                    cut[ny, nx] = True
                    q.append((ny, nx))

    cut_count = int(cut.sum())
    if cut_count > int(w * h * 0.12):
        arr[cut, 3] = 0
    return Image.fromarray(arr, "RGBA")


def find_grid_cell(img: Image.Image, cols: int, rows: int, col: int, row: int, trim_px: int = 4) -> Image.Image:
    w, h = img.size
    x0 = int(round(w * col / cols)) + trim_px
    x1 = int(round(w * (col + 1) / cols)) - trim_px
    y0 = int(round(h * row / rows)) + trim_px
    y1 = int(round(h * (row + 1) / rows)) - trim_px
    return img.crop((x0, y0, x1, y1))


def find_divider_cropped(img: Image.Image, cols: int, rows: int, col: int, row: int, trim_frac: float = 0.012) -> Image.Image:
    w, h = img.size
    cw, ch = w / cols, h / rows
    px, py = int(round(cw * trim_frac)), int(round(ch * trim_frac))
    x0 = int(round(col * cw)) + px
    x1 = int(round((col + 1) * cw)) - px
    y0 = int(round(row * ch)) + py
    y1 = int(round((row + 1) * ch)) - py
    return img.crop((x0, y0, x1, y1))


def make_map_boss_icon(sprite_rgba: Image.Image, size: int = 128) -> Image.Image:
    """Create a dark-ink silhouette map boss icon matching map_boss_*.png."""
    base = fit_contain_rgba(sprite_rgba, size, size, pad=8, align_bottom=False)
    arr = np.array(base, dtype=np.uint8)
    alpha = arr[..., 3]
    out = np.zeros_like(arr)
    # Dark gothic espresso ink silhouette with slight warm gold rim feel
    out[..., 0] = 42
    out[..., 1] = 28
    out[..., 2] = 22
    out[..., 3] = alpha
    return Image.fromarray(out, "RGBA")


def save_png(img: Image.Image, rel_path: str) -> Path:
    dst = RES_IMAGES / rel_path
    dst.parent.mkdir(parents=True, exist_ok=True)
    img.save(dst, "PNG", optimize=True)
    return dst


def build_qa_sheet(entries: List[Tuple[str, Path]]) -> None:
    cols = 8
    cell_w, cell_h = 180, 180
    rows = math.ceil(len(entries) / cols)
    canvas = Image.new("RGB", (cols * cell_w, rows * cell_h), (48, 44, 58))
    draw = ImageDraw.Draw(canvas)

    # Subtle checkerboard background per cell so transparency is unmistakable
    chk = Image.new("RGB", (cell_w - 8, cell_h - 26), (56, 52, 66))
    cd = ImageDraw.Draw(chk)
    step = 16
    for y in range(0, chk.height, step):
        for x in range(0, chk.width, step):
            if ((x // step) + (y // step)) % 2 == 0:
                cd.rectangle([x, y, x + step - 1, y + step - 1], fill=(74, 70, 86))

    for i, (label, path) in enumerate(entries):
        r, c = divmod(i, cols)
        ox, oy = c * cell_w, r * cell_h
        canvas.paste(chk, (ox + 4, oy + 4))
        im = Image.open(path).convert("RGBA")
        im.thumbnail((cell_w - 14, cell_h - 32), Image.Resampling.LANCZOS)
        dx = ox + 4 + (chk.width - im.width) // 2
        dy = oy + 4 + (chk.height - im.height) // 2
        canvas.paste(im, (dx, dy), im)
        draw.text((ox + 6, oy + cell_h - 20), label[:24], fill=(242, 232, 200))

    QA_OUT.parent.mkdir(parents=True, exist_ok=True)
    canvas.save(QA_OUT, "PNG", optimize=True)
    print(f"[QA] Saved contact sheet ({len(entries)} assets) -> {QA_OUT}")


def crop_connected_medallion(cell: Image.Image, target_size: int = 128, pad: int = 4) -> Image.Image:
    """Chroma-key a single medallion cell and fit its exact opaque circle uniformly."""
    clean = remove_chroma_green(cell, interior_key=False, mode="standard", despill=True)
    # Remove any isolated 1-2px specks before bounding-box fit
    arr = np.array(clean, dtype=np.uint8)
    alpha = arr[..., 3]
    ys, xs = np.where(alpha > 24)
    if len(xs) > 0 and len(ys) > 0:
        x0, x1 = int(xs.min()), int(xs.max()) + 1
        y0, y1 = int(ys.min()), int(ys.max()) + 1
        clean = clean.crop((x0, y0, x1, y1))
    # Force square centered fit so all 6 medallions have identical circular diameter
    sw, sh = clean.size
    side = max(sw, sh)
    sq = Image.new("RGBA", (side, side), (0, 0, 0, 0))
    sq.paste(clean, ((side - sw) // 2, (side - sh) // 2), clean)
    inner = max(8, target_size - pad * 2)
    resized = sq.resize((inner, inner), Image.Resampling.LANCZOS)
    canvas = Image.new("RGBA", (target_size, target_size), (0, 0, 0, 0))
    canvas.paste(resized, (pad, pad), resized)
    return canvas


def normalize_hero_sprite(src_rgba: Image.Image, target_body_h: int, canvas_w: int = 280, canvas_h: int = 280, pad_bottom: int = 8) -> Image.Image:
    """Normalize a full-body hero sprite onto a uniform bottom-aligned canvas by visual body height."""
    arr = np.array(src_rgba.convert("RGBA"), dtype=np.uint8)
    ys, xs = np.where(arr[..., 3] > 20)
    if len(xs) == 0 or len(ys) == 0:
        return src_rgba
    crop = src_rgba.convert("RGBA").crop((int(xs.min()), int(ys.min()), int(xs.max()) + 1, int(ys.max()) + 1))
    cw, ch = crop.size
    # Scale primarily by target body height, clamped only if horizontal blade exceeds canvas width
    scale = min(target_body_h / max(1, ch), (canvas_w - 8) / max(1, cw))
    nw = max(1, int(round(cw * scale)))
    nh = max(1, int(round(ch * scale)))
    resized = crop.resize((nw, nh), Image.Resampling.LANCZOS)
    canvas = Image.new("RGBA", (canvas_w, canvas_h), (0, 0, 0, 0))
    dx = (canvas_w - nw) // 2
    dy = canvas_h - pad_bottom - nh
    canvas.paste(resized, (dx, dy), resized)
    return canvas


def main() -> int:
    qa_entries: List[Tuple[str, Path]] = []

    def reg(label: str, path: Path) -> None:
        qa_entries.append((label, path))

    # 1. Heroes (2x1 Defect & Fool from Nano Banana sheet) -> normalized 280x280 RGBA
    heroes_sheet = Image.open(ARTIFACT_DIR / "sts2_heroes_defect_fool_2x1_1798365263625.jpg")
    for idx, (name, body_h) in enumerate((("hero_defect", 216), ("hero_fool", 216))):
        cell = find_grid_cell(heroes_sheet, 2, 1, idx, 0, trim_px=4)
        clean = remove_chroma_green(cell, interior_key=False, mode="standard", despill=True)
        out = normalize_hero_sprite(clean, target_body_h=body_h, canvas_w=280, canvas_h=280, pad_bottom=8)
        reg(name, save_png(out, f"sprites/{name}.png"))

    # 1b. Normalize existing 4 hero sprites onto the SAME 280x280 bottom-aligned baseline
    # Preserve clean existing PNGs on disk by normalizing from current transparent alpha
    for name, body_h in (
        ("hero_ironclad", 206),
        ("hero_silent", 214),
        ("hero_necrobinder", 214),
        ("hero_regent", 214),
    ):
        existing = RES_IMAGES / "sprites" / f"{name}.png"
        if existing.exists():
            im = Image.open(existing).convert("RGBA")
            out = normalize_hero_sprite(im, target_body_h=body_h, canvas_w=280, canvas_h=280, pad_bottom=8)
            reg(name, save_png(out, f"sprites/{name}.png"))

    # 2. Unified ALL 6 Hero Portrait Medallions (3x2) -> 128x128 RGBA
    unified_portraits_path = ARTIFACT_DIR / "sts2_hero_portraits_6x_3x2_1798379533506.jpg"
    if unified_portraits_path.exists():
        up_sheet = Image.open(unified_portraits_path)
        portrait_specs = [
            ("char_btn_ironclad",    0, 0),
            ("char_btn_silent",      1, 0),
            ("char_btn_necrobinder", 2, 0),
            ("char_btn_regent",      0, 1),
            ("char_btn_defect",      1, 1),
            ("char_btn_fool",        2, 1),
        ]
        for name, c, r in portrait_specs:
            # No trim on outer edge so medallion rims stay intact; clean interior gaps with chroma key
            w, h = up_sheet.size
            x0 = int(round(w * c / 3))
            x1 = int(round(w * (c + 1) / 3))
            y0 = int(round(h * r / 2))
            y1 = int(round(h * (r + 1) / 2))
            cell = up_sheet.crop((x0, y0, x1, y1))
            out = crop_connected_medallion(cell, target_size=128, pad=4)
            reg(name, save_png(out, f"ui/{name}.png"))
    else:
        crests_sheet = Image.open(ARTIFACT_DIR / "sts2_crests_defect_fool_2x1_1798365276804.jpg")
        for idx, name in enumerate(("char_btn_defect", "char_btn_fool")):
            cell = find_grid_cell(crests_sheet, 2, 1, idx, 0, trim_px=4)
            clean = remove_chroma_green(cell, interior_key=False, mode="standard", despill=True)
            out = fit_contain_rgba(clean, 128, 128, pad=4)
            reg(name, save_png(out, f"ui/{name}.png"))

    # 3. Card Frames (4x2) -> 240x330 RGBA with transparent art window cutout
    frames_sheet = Image.open(ARTIFACT_DIR / "sts2_card_frames_4x2_1798365265366.jpg")
    frame_names = [
        ("card_frame_defect_attack", 0, 0),
        ("card_frame_defect_skill",  1, 0),
        ("card_frame_defect_power",  2, 0),
        ("card_frame_quest",         3, 0),
        ("card_frame_fool_attack",   0, 1),
        ("card_frame_fool_skill",    1, 1),
        ("card_frame_fool_power",    2, 1),
        ("card_frame_ancient_special", 3, 1),
    ]
    for name, c, r in frame_names:
        cell = find_grid_cell(frames_sheet, 4, 2, c, r, trim_px=2)
        clean = remove_chroma_green(cell, interior_key=False, mode="frame", despill=True)
        cutout = punch_card_art_window(clean)
        out = fit_contain_rgba(cutout, 240, 330, pad=2)
        reg(name, save_png(out, f"cards/{name}.png"))

    # 4. Orbs, Energy Orbs & Starter/Ancient Relics (4x4)
    orbs_sheet = Image.open(ARTIFACT_DIR / "sts2_orbs_relics_ui_4x4_refined_1798365332419.jpg")
    orbs_spec = [
        ("ui/energy_orb_defect_bg.png",     0, 0, 112, False, "standard"),
        ("ui/energy_orb_defect_ring.png",   1, 0, 112, True,  "standard"),
        ("ui/energy_orb_fool_bg.png",       2, 0, 112, False, "standard"),
        ("ui/energy_orb_fool_ring.png",     3, 0, 112, True,  "standard"),
        ("ui/orb_lightning.png",            0, 1,  96, False, "standard"),
        ("ui/orb_frost.png",                1, 1,  96, False, "standard"),
        ("ui/orb_dark.png",                 2, 1,  96, False, "standard"),
        ("ui/orb_plasma.png",               3, 1,  96, False, "standard"),
        ("ui/orb_glass.png",                0, 2,  96, False, "standard"),
        ("relics/relic_cracked_core.png",   1, 2,  64, True,  "standard"),
        ("relics/relic_infused_core.png",   2, 2,  64, True,  "standard"),
        ("relics/relic_song_bow.png",       3, 2,  64, True,  "tight"),
        ("relics/relic_storyteller.png",    0, 3,  64, True,  "tight"),
        ("relics/relic_divine_right.png",   1, 3,  64, True,  "standard"),
        ("relics/relic_divine_destiny.png", 2, 3,  64, True,  "standard"),
        ("relics/relic_phylactery_unbound.png", 3, 3, 64, False, "standard"),
    ]
    for rel, c, r, sz, intr, md in orbs_spec:
        cell = find_grid_cell(orbs_sheet, 4, 4, c, r, trim_px=2)
        clean = remove_chroma_green(cell, interior_key=intr, mode=md, despill=True)
        out = fit_contain_rgba(clean, sz, sz, pad=2)
        reg(Path(rel).stem, save_png(out, rel))

    # 5. Act Combat Arenas (1280x720 RGB)
    arenas = [
        ("bg/bg_combat_overgrowth.png", "bg_combat_overgrowth_1798365269982.jpg"),
        ("bg/bg_combat_underdocks.png", "bg_combat_underdocks_1798365283125.jpg"),
        ("bg/bg_combat_glory.png",      "bg_combat_glory_1798365347423.jpg"),
    ]
    for rel, fname in arenas:
        im = Image.open(ARTIFACT_DIR / fname)
        out = fit_cover(im, 1280, 720)
        reg(Path(rel).stem, save_png(out, rel))

    # 6. Eight Ancients (2 sheets x 2x2 -> 360x360 RGB)
    anc1 = Image.open(ARTIFACT_DIR / "sts2_ancients_sheet1_2x2_v2_1798365325231.jpg")
    anc2 = Image.open(ARTIFACT_DIR / "sts2_ancients_sheet2_2x2_1798365271625.jpg")
    anc_map = [
        (anc1, "ancient_neow",      0, 0),
        (anc1, "ancient_orobas",    1, 0),
        (anc1, "ancient_pael",      0, 1),
        (anc1, "ancient_tezcatara", 1, 1),
        (anc2, "ancient_darv",      0, 0),
        (anc2, "ancient_nonupeipe", 1, 0),
        (anc2, "ancient_tanx",      0, 1),
        (anc2, "ancient_vakuu",     1, 1),
    ]
    for sheet, name, c, r in anc_map:
        cell = find_divider_cropped(sheet, 2, 2, c, r, trim_frac=0.015)
        out = fit_cover(cell, 360, 360)
        reg(name, save_png(out, f"events/{name}.png"))

    # 7. Act 3 Bosses & Elites (3x2 -> 300x290 / 260x250 RGBA + 3 map_boss_*.png)
    boss_sheet = Image.open(ARTIFACT_DIR / "sts2_bosses_act3_elites_3x2_1798365265174.jpg")
    boss_specs = [
        ("enemy_boss_queen",            0, 0, 300, 290, True),
        ("enemy_boss_test_subject",     1, 0, 300, 290, True),
        ("enemy_boss_aeonglass",        2, 0, 300, 290, True),
        ("enemy_elite_phrog_parasite",  0, 1, 260, 250, False),
        ("enemy_elite_decimillipede",   1, 1, 260, 250, False),
        ("enemy_elite_mecha_knight",    2, 1, 260, 250, False),
    ]
    for name, c, r, w, h, is_boss in boss_specs:
        cell = find_grid_cell(boss_sheet, 3, 2, c, r, trim_px=4)
        clean = remove_chroma_green(cell, interior_key=False, mode="standard", despill=True)
        out = fit_contain_rgba(clean, w, h, pad=6, align_bottom=True)
        reg(name, save_png(out, f"sprites/{name}.png"))
        if is_boss:
            map_icon_name = name.replace("enemy_boss_", "map_boss_")
            save_png(make_map_boss_icon(out, 128), f"map/{map_icon_name}.png")

    # 8. Core STS2 Card Art (4x3 -> 200x140 RGB)
    cards_sheet = Image.open(ARTIFACT_DIR / "sts2_core_cards_4x3_1798365266181.jpg")
    card_names = [
        ("art_strike_b",       0, 0),
        ("art_defend_b",       1, 0),
        ("art_zap",            2, 0),
        ("art_dualcast",       3, 0),
        ("art_ball_lightning", 0, 1),
        ("art_cold_snap",      1, 1),
        ("art_darkness",       2, 1),
        ("art_glass_orb",      3, 1),
        ("art_strike_f",       0, 2),
        ("art_defend_f",       1, 2),
        ("art_foolish_shot",   2, 2),
        ("art_dislodge",       3, 2),
    ]
    for name, c, r in card_names:
        cell = find_divider_cropped(cards_sheet, 4, 3, c, r, trim_frac=0.018)
        out = fit_cover(cell, 200, 140)
        reg(name, save_png(out, f"cards/{name}.png"))

    # 9. Regular STS2 Monsters (4x3 -> 210x210 RGBA)
    mons_sheet = Image.open(ARTIFACT_DIR / "sts2_regular_monsters_4x3_1798365293201.jpg")
    mon_specs = [
        ("enemy_nibbit",           0, 0, False),
        ("enemy_corpse_slug",      1, 0, False),
        ("enemy_toadpole",         2, 0, False),
        ("enemy_haunted_ship",     3, 0, False),
        ("enemy_bowlbug",          0, 1, False),
        ("enemy_ovicopter",        1, 1, False),
        ("enemy_spiny_toad",       2, 1, False),
        ("enemy_the_obscura",      3, 1, False),
        ("enemy_axebot",           0, 2, False),
        ("enemy_frog_knight",      1, 2, False),
        ("enemy_owl_magistrate",   2, 2, False),
        ("enemy_scroll_of_biting", 3, 2, False),
    ]
    for name, c, r, intr in mon_specs:
        cell = find_grid_cell(mons_sheet, 4, 3, c, r, trim_px=3)
        clean = remove_chroma_green(cell, interior_key=intr, mode="standard", despill=True)
        out = fit_contain_rgba(clean, 210, 210, pad=5, align_bottom=True)
        reg(name, save_png(out, f"sprites/{name}.png"))

    build_qa_sheet(qa_entries)
    print(f"[DONE] Exported {len(qa_entries)} primary assets + 3 map boss icons ({len(qa_entries) + 3} PNGs total).")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
