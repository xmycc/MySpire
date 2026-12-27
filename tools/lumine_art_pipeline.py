#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
Lumine (Genshin Impact Traveler) Art Slicer, Chroma-Key Cleaner, Animation Packer & QA Sheet Generator.
Reuses chroma-key and valley-aware slicing helpers from sts2_art_pipeline.py & anim_pipeline.py.
"""

import json
import math
import sys
from collections import deque
from pathlib import Path
from typing import Dict, List, Optional, Tuple

import numpy as np
from PIL import Image, ImageDraw, ImageFilter

sys.stdout.reconfigure(encoding="utf-8")

ROOT = Path(r"e:\testspire2")
TOOLS_DIR = ROOT / "tools"
if str(TOOLS_DIR) not in sys.path:
    sys.path.insert(0, str(TOOLS_DIR))

from sts2_art_pipeline import (  # noqa: E402
    crop_connected_medallion,
    find_divider_cropped,
    find_grid_cell,
    fit_contain_rgba,
    fit_cover,
    normalize_hero_sprite,
    punch_card_art_window,
    remove_chroma_green,
)
from anim_pipeline import slice_grid_valley_aware  # noqa: E402

RES_IMAGES = ROOT / "Resources" / "images"
RES_ANIMS = RES_IMAGES / "anims"
RES_DATA = ROOT / "Resources" / "data"
ART_DIR = Path(r"C:\Users\XMY\.gemini\antigravity\brain\7fe60120-48f0-4225-b954-9853ad6ce516")
SHEET1_DIR = Path(r"C:\Users\XMY\.gemini\antigravity\brain\7fc5cc05-ad6e-487b-8c4d-9ed54c87f8bd")
QA_OUT = ART_DIR / "scratch" / "lumine_art_qa.png"

STATIC_HERO = ART_DIR / "lumine_combat_sprite_1798385335986.jpg"
MEDALLION = ART_DIR / "lumine_medallion_1798385326854.jpg"
ACTION_SHEET = ART_DIR / "lumine_sprite_sheet_6x3_1798385332248.jpg"
IDLE_18F_SHEET = ART_DIR / "lumine_idle_spritesheet_6x3_1798385333831.jpg"
UI_SHEET = ART_DIR / "lumine_ui_spritesheet_1798385331313.jpg"
CARD_SHEET_1 = ART_DIR / "lumine_card_sheet_4x3_1798385360324.jpg"
CARD_SHEET_2 = ART_DIR / "lumine_geo_electro_cards_sheet_1798385360856.jpg"
CARD_SHEET_3 = ART_DIR / "lumine_dendro_hydro_cards_sheet_1798385355956.jpg"
CARD_SHEET_4 = ART_DIR / "lumine_pyro_cryo_card_sheet_1798385365879.jpg"


def remove_chroma_magenta(img: Image.Image, interior_key: bool = True) -> Image.Image:
    rgba = np.array(img.convert("RGBA"), dtype=np.uint8)
    h, w, _ = rgba.shape
    r = rgba[..., 0].astype(np.float32)
    g = rgba[..., 1].astype(np.float32)
    b = rgba[..., 2].astype(np.float32)
    dom = np.minimum(r, b) - g
    mag = (dom > 42.0) & (r > 95.0) & (b > 95.0) & (np.abs(r - b) < 90.0)
    if interior_key:
        bg = mag.copy()
    else:
        bg = np.zeros((h, w), dtype=bool)
        q: deque = deque()
        for x in range(w):
            if mag[0, x]:
                bg[0, x] = True
                q.append((0, x))
            if mag[h - 1, x] and not bg[h - 1, x]:
                bg[h - 1, x] = True
                q.append((h - 1, x))
        for y in range(h):
            if mag[y, 0] and not bg[y, 0]:
                bg[y, 0] = True
                q.append((y, 0))
            if mag[y, w - 1] and not bg[y, w - 1]:
                bg[y, w - 1] = True
                q.append((y, w - 1))
        while q:
            cy, cx = q.popleft()
            for ny, nx in ((cy - 1, cx), (cy + 1, cx), (cy, cx - 1), (cy, cx + 1)):
                if 0 <= ny < h and 0 <= nx < w and not bg[ny, nx] and mag[ny, nx]:
                    bg[ny, nx] = True
                    q.append((ny, nx))
    alpha = rgba[..., 3].copy()
    alpha[bg] = 0
    pad = np.pad(bg, 1, mode="constant", constant_values=True)
    near_bg = (
        pad[:-2, 1:-1] | pad[2:, 1:-1] | pad[1:-1, :-2] | pad[1:-1, 2:]
    ) & (~bg)
    spill = near_bg & (dom > 16.0)
    rgba[..., 0] = np.where(spill, np.minimum(r, g + 16.0), r).astype(np.uint8)
    rgba[..., 2] = np.where(spill, np.minimum(b, g + 16.0), b).astype(np.uint8)
    fringe = near_bg & (dom > 28.0)
    rgba[..., 3] = np.where(fringe, (alpha * 0.35).astype(np.uint8), alpha)
    return Image.fromarray(rgba, "RGBA")


def save_png(img: Image.Image, rel_path: str) -> Path:
    dst = RES_IMAGES / rel_path
    dst.parent.mkdir(parents=True, exist_ok=True)
    img.save(dst, "PNG", optimize=True)
    return dst


def pack_lumine_sheet(
    raw_path: Path,
    fw: int,
    fh: int,
    target_h: float,
    out_sheet: Path,
    lock_center_indices: set,
    label: str,
) -> Path:
    cols, rows = 6, 3
    raw = Image.open(raw_path).convert("RGBA")
    cells = slice_grid_valley_aware(raw, cols, rows, "green")

    extracted = []
    ref_heights = []
    max_raw_w = 1.0
    max_raw_h = 1.0
    coverages = []

    for idx, cell in enumerate(cells):
        clean = remove_chroma_green(cell, interior_key=False, mode="standard", despill=True)
        arr = np.array(clean, dtype=np.uint8)
        alpha = arr[..., 3]
        cov = float((alpha > 20).mean()) * 100.0
        coverages.append(cov)
        ys, xs = np.where(alpha > 20)
        if len(xs) == 0:
            bbox = (0, 0, cell.width, cell.height)
            cx = cell.width * 0.5
        else:
            x0, x1 = int(xs.min()), int(xs.max()) + 1
            y0, y1 = int(ys.min()), int(ys.max()) + 1
            bbox = (x0, y0, x1, y1)
            cx = float(np.median(xs))
            max_raw_w = max(max_raw_w, float(x1 - x0))
            max_raw_h = max(max_raw_h, float(y1 - y0))
            if not lock_center_indices or idx in lock_center_indices:
                ref_heights.append(float(y1 - y0))
        extracted.append((clean, bbox, cx, float(cell.width)))

    med_ref_h = float(np.median(ref_heights)) if ref_heights else max_raw_h
    scale = min(
        target_h / max(1.0, med_ref_h),
        (fw - 14.0) / max(1.0, max_raw_w),
        (fh - 18.0) / max(1.0, max_raw_h),
    )

    sheet = Image.new("RGBA", (cols * fw, rows * fh), (0, 0, 0, 0))
    baseline_pad = 8

    for idx, (rgba, bbox, cx_cell, cell_w) in enumerate(extracted):
        r, c = divmod(idx, cols)
        ox, oy = c * fw, r * fh
        x0, y0, x1, y1 = bbox
        cropped = rgba.crop(bbox)
        nw = max(1, int(round(cropped.width * scale)))
        nh = max(1, int(round(cropped.height * scale)))
        resized = cropped.resize((nw, nh), Image.Resampling.LANCZOS)

        if idx in lock_center_indices:
            cx_crop_scaled = (cx_cell - x0) * scale
            paste_x = int(round(fw * 0.5 - cx_crop_scaled))
        else:
            cx_scaled = (x0 - cell_w * 0.5) * scale
            paste_x = int(round(fw * 0.5 + cx_scaled))

        paste_x = max(2, min(fw - nw - 2, paste_x))
        paste_y = max(2, fh - baseline_pad - nh)
        sheet.paste(resized, (ox + paste_x, oy + paste_y), resized)

    out_sheet.parent.mkdir(parents=True, exist_ok=True)
    sheet.save(out_sheet, "PNG")
    print(f"[anim] {label}: saved {out_sheet.name} ({sheet.width}x{sheet.height}) alpha={min(coverages):.1f}%..{max(coverages):.1f}%")
    return out_sheet


def draw_supersampled_power_icon(kind: str, size: int = 64) -> Image.Image:
    """High-DPI 4x supersampled elemental status icon fallback (only used if Banana 3 sheet absent)."""
    s = size * 4
    img = Image.new("RGBA", (s, s), (0, 0, 0, 0))
    d = ImageDraw.Draw(img)
    cx, cy = s // 2, s // 2

    palettes = {
        "pyro":          ((255, 102, 48),  (255, 224, 128), (112, 24, 14)),
        "hydro":         ((56, 178, 255),  (196, 244, 255), (14, 58, 124)),
        "cryo":          ((116, 224, 255), (236, 252, 255), (28, 86, 124)),
        "electro":       ((188, 96, 255),  (242, 206, 255), (68, 22, 118)),
        "dendro":        ((118, 224, 72),  (222, 255, 184), (24, 86, 28)),
        "anemo":         ((76, 232, 192),  (204, 255, 242), (16, 86, 76)),
        "geo":           ((246, 192, 54),  (255, 244, 176), (104, 68, 12)),
        "quicken":       ((148, 242, 92),  (222, 152, 255), (42, 74, 48)),
        "frozen":        ((118, 218, 255), (240, 252, 255), (22, 68, 112)),
        "burning":       ((255, 86, 36),   (142, 242, 92),  (118, 22, 12)),
        "mastery":       ((192, 212, 255), (255, 238, 168), (48, 52, 108)),
        "freeze_immune": ((166, 208, 232), (240, 250, 255), (42, 64, 88)),
    }
    fg, hi, bg = palettes.get(kind, palettes["mastery"])

    # Soft dark circular medallion base with bright glowing rim
    r_outer = int(s * 0.44)
    d.ellipse([cx - r_outer, cy - r_outer, cx + r_outer, cy + r_outer], fill=bg + (242,), outline=fg + (255,), width=12)
    r_in = int(s * 0.36)
    d.ellipse([cx - r_in, cy - r_in, cx + r_in, cy + r_in], outline=hi + (200,), width=4)

    if kind in ("pyro", "burning"):
        # Stylized teardrop flame
        pts = [(cx, int(s * 0.16)), (int(s * 0.72), int(s * 0.56)), (int(s * 0.62), int(s * 0.78)),
               (cx, int(s * 0.84)), (int(s * 0.38), int(s * 0.78)), (int(s * 0.28), int(s * 0.56))]
        d.polygon(pts, fill=fg + (255,), outline=hi + (255,))
        inner = [(cx, int(s * 0.38)), (int(s * 0.59), int(s * 0.62)), (cx, int(s * 0.76)), (int(s * 0.41), int(s * 0.62))]
        d.polygon(inner, fill=hi + (255,))
        if kind == "burning":
            d.ellipse([cx - 18, int(s * 0.60) - 18, cx + 18, int(s * 0.60) + 18], fill=(112, 238, 72, 240))
    elif kind == "hydro":
        pts = [(cx, int(s * 0.16)), (int(s * 0.72), int(s * 0.58)), (int(s * 0.62), int(s * 0.80)),
               (cx, int(s * 0.84)), (int(s * 0.38), int(s * 0.80)), (int(s * 0.28), int(s * 0.58))]
        d.polygon(pts, fill=fg + (255,), outline=hi + (255,))
        d.ellipse([int(s * 0.38), int(s * 0.50), int(s * 0.56), int(s * 0.70)], fill=hi + (235,))
    elif kind == "cryo":
        for i in range(6):
            ang = i * math.pi / 3.0
            ex = cx + int(math.cos(ang) * s * 0.30)
            ey = cy + int(math.sin(ang) * s * 0.30)
            d.line([cx, cy, ex, ey], fill=hi + (255,), width=14)
        d.ellipse([cx - 24, cy - 24, cx + 24, cy + 24], fill=fg + (255,), outline=hi + (255,))
    elif kind == "electro":
        pts = [(int(s * 0.58), int(s * 0.16)), (int(s * 0.32), int(s * 0.52)), (int(s * 0.50), int(s * 0.52)),
               (int(s * 0.40), int(s * 0.84)), (int(s * 0.70), int(s * 0.44)), (int(s * 0.52), int(s * 0.44))]
        d.polygon(pts, fill=hi + (255,), outline=fg + (255,))
    elif kind == "dendro":
        pts = [(cx, int(s * 0.18)), (int(s * 0.76), int(s * 0.48)), (cx, int(s * 0.82)), (int(s * 0.24), int(s * 0.48))]
        d.polygon(pts, fill=fg + (255,), outline=hi + (255,))
        d.line([cx, int(s * 0.26), cx, int(s * 0.78)], fill=hi + (255,), width=10)
    elif kind == "anemo":
        d.arc([int(s * 0.24), int(s * 0.24), int(s * 0.76), int(s * 0.76)], start=200, end=90, fill=hi + (255,), width=18)
        d.arc([int(s * 0.34), int(s * 0.34), int(s * 0.66), int(s * 0.66)], start=20, end=270, fill=fg + (255,), width=14)
        d.ellipse([cx - 16, cy - 16, cx + 16, cy + 16], fill=hi + (255,))
    elif kind == "geo":
        pts = [(cx, int(s * 0.18)), (int(s * 0.76), cy), (cx, int(s * 0.82)), (int(s * 0.24), cy)]
        d.polygon(pts, fill=fg + (255,), outline=hi + (255,))
        inner = [(cx, int(s * 0.30)), (int(s * 0.64), cy), (cx, int(s * 0.70)), (int(s * 0.36), cy)]
        d.polygon(inner, fill=hi + (235,))
    elif kind == "quicken":
        pts = [(cx, int(s * 0.18)), (int(s * 0.76), cy), (cx, int(s * 0.82)), (int(s * 0.24), cy)]
        d.polygon(pts, fill=fg + (255,), outline=hi + (255,))
        bolt = [(int(s * 0.56), int(s * 0.24)), (int(s * 0.38), int(s * 0.52)), (int(s * 0.54), int(s * 0.52)), (int(s * 0.44), int(s * 0.76))]
        d.line(bolt, fill=hi + (255,), width=14)
    elif kind in ("frozen", "freeze_immune"):
        pts = [(cx, int(s * 0.18)), (int(s * 0.76), int(s * 0.36)), (int(s * 0.72), int(s * 0.68)),
               (cx, int(s * 0.84)), (int(s * 0.28), int(s * 0.68)), (int(s * 0.24), int(s * 0.36))]
        d.polygon(pts, fill=fg + (230,), outline=hi + (255,))
        if kind == "freeze_immune":
            d.line([int(s * 0.34), int(s * 0.34), int(s * 0.66), int(s * 0.66)], fill=(255, 255, 255, 255), width=14)
            d.line([int(s * 0.66), int(s * 0.34), int(s * 0.34), int(s * 0.66)], fill=(255, 255, 255, 255), width=14)
        else:
            d.line([cx, int(s * 0.28), cx, int(s * 0.72)], fill=hi + (255,), width=12)
            d.line([int(s * 0.34), cy, int(s * 0.66), cy], fill=hi + (255,), width=12)
    else:  # mastery: 7-color radiant four-point star compass
        pts = []
        for i in range(8):
            ang = i * math.pi / 4.0 - math.pi / 2.0
            r = s * (0.34 if i % 2 == 0 else 0.13)
            pts.append((cx + int(math.cos(ang) * r), cy + int(math.sin(ang) * r)))
        d.polygon(pts, fill=hi + (255,), outline=fg + (255,))
        dot_cols = [(255, 92, 64), (56, 180, 255), (132, 232, 255), (196, 108, 255), (118, 224, 72), (76, 232, 192), (246, 196, 62)]
        for i, dc in enumerate(dot_cols):
            ang = i * (2.0 * math.pi / 7.0) - math.pi / 2.0
            dx = cx + int(math.cos(ang) * s * 0.28)
            dy = cy + int(math.sin(ang) * s * 0.28)
            d.ellipse([dx - 11, dy - 11, dx + 11, dy + 11], fill=dc + (255,))

    return img.resize((size, size), Image.Resampling.LANCZOS)


def draw_supersampled_relic_icon(name: str, color_a: Tuple[int, int, int], color_b: Tuple[int, int, int], motif: str, size: int = 64) -> Image.Image:
    """High-DPI 4x supersampled relic icon fallback (only used if Banana 3 sheet absent)."""
    s = size * 4
    img = Image.new("RGBA", (s, s), (0, 0, 0, 0))
    d = ImageDraw.Draw(img)
    cx, cy = s // 2, s // 2
    d.ellipse([16, 16, s - 16, s - 16], fill=(24, 24, 38, 236), outline=color_a + (255,), width=12)
    d.ellipse([34, 34, s - 34, s - 34], outline=color_b + (210,), width=5)
    if motif == "monolith":
        d.polygon([(cx - 32, int(s * 0.78)), (cx + 32, int(s * 0.78)), (cx + 22, int(s * 0.36)), (cx - 22, int(s * 0.36))], fill=(182, 194, 210, 255), outline=color_a + (255,))
        d.polygon([(cx, int(s * 0.14)), (cx + 26, int(s * 0.28)), (cx, int(s * 0.42)), (cx - 26, int(s * 0.28))], fill=color_b + (255,))
    elif motif == "prism":
        d.polygon([(cx, int(s * 0.16)), (int(s * 0.78), cy), (cx, int(s * 0.84)), (int(s * 0.22), cy)], fill=color_b + (235,), outline=(255, 255, 255, 255))
        d.polygon([(cx, int(s * 0.28)), (int(s * 0.64), cy), (cx, int(s * 0.72)), (int(s * 0.36), cy)], fill=color_a + (255,))
    elif motif == "blade":
        d.line([int(s * 0.26), int(s * 0.76), int(s * 0.74), int(s * 0.22)], fill=(238, 246, 255, 255), width=18)
        d.line([int(s * 0.24), int(s * 0.56), int(s * 0.48), int(s * 0.76)], fill=color_a + (255,), width=14)
        d.ellipse([int(s * 0.18), int(s * 0.70), int(s * 0.34), int(s * 0.86)], fill=color_b + (255,))
    elif motif == "watch":
        d.ellipse([int(s * 0.24), int(s * 0.26), int(s * 0.76), int(s * 0.78)], fill=(48, 42, 34, 255), outline=color_a + (255,), width=14)
        d.line([cx, cy, cx, int(s * 0.36)], fill=color_b + (255,), width=10)
        d.line([cx, cy, int(s * 0.66), cy], fill=(255, 240, 180, 255), width=10)
    elif motif == "chime":
        d.arc([int(s * 0.30), int(s * 0.22), int(s * 0.70), int(s * 0.68)], start=180, end=0, fill=color_a + (255,), width=16)
        d.polygon([(int(s * 0.28), int(s * 0.62)), (int(s * 0.72), int(s * 0.62)), (int(s * 0.62), int(s * 0.34)), (int(s * 0.38), int(s * 0.34))], fill=color_b + (245,))
        d.ellipse([cx - 12, int(s * 0.64), cx + 12, int(s * 0.86)], fill=color_a + (255,))
    elif motif == "tome":
        d.rectangle([int(s * 0.26), int(s * 0.24), int(s * 0.74), int(s * 0.76)], fill=color_a + (255,), outline=color_b + (255,), width=10)
        d.rectangle([int(s * 0.34), int(s * 0.32), int(s * 0.66), int(s * 0.68)], fill=(38, 48, 86, 255))
        d.ellipse([cx - 18, cy - 18, cx + 18, cy + 18], fill=color_b + (255,))
    else:  # teapot
        d.ellipse([int(s * 0.26), int(s * 0.36), int(s * 0.74), int(s * 0.76)], fill=color_b + (255,), outline=color_a + (255,), width=10)
        d.ellipse([int(s * 0.38), int(s * 0.22), int(s * 0.62), int(s * 0.40)], fill=color_a + (255,))
        d.line([int(s * 0.72), int(s * 0.50), int(s * 0.84), int(s * 0.38)], fill=color_b + (255,), width=12)
    return img.resize((size, size), Image.Resampling.LANCZOS)


def build_qa_sheet(entries: List[Tuple[str, Path]]) -> None:
    cols = 8
    cell_w, cell_h = 160, 150
    rows = math.ceil(len(entries) / cols)
    canvas = Image.new("RGB", (cols * cell_w, rows * cell_h), (38, 36, 48))
    draw = ImageDraw.Draw(canvas)
    chk = Image.new("RGB", (cell_w - 8, cell_h - 24), (50, 48, 62))
    cd = ImageDraw.Draw(chk)
    for y in range(0, chk.height, 14):
        for x in range(0, chk.width, 14):
            if ((x // 14) + (y // 14)) % 2 == 0:
                cd.rectangle([x, y, x + 13, y + 13], fill=(68, 66, 80))
    for i, (label, path) in enumerate(entries):
        r, c = divmod(i, cols)
        ox, oy = c * cell_w, r * cell_h
        canvas.paste(chk, (ox + 4, oy + 4))
        im = Image.open(path).convert("RGBA")
        im.thumbnail((cell_w - 14, cell_h - 30), Image.Resampling.LANCZOS)
        dx = ox + 4 + (chk.width - im.width) // 2
        dy = oy + 4 + (chk.height - im.height) // 2
        canvas.paste(im, (dx, dy), im)
        draw.text((ox + 6, oy + cell_h - 18), label[:20], fill=(242, 232, 200))
    QA_OUT.parent.mkdir(parents=True, exist_ok=True)
    canvas.save(QA_OUT, "PNG", optimize=True)
    print(f"[QA] Saved {len(entries)} assets contact sheet -> {QA_OUT}")


def main() -> int:
    qa: List[Tuple[str, Path]] = []

    def reg(label: str, p: Path) -> None:
        qa.append((label, p))

    # 1. Static Hero Sprite (280x280 RGBA bottom-aligned)
    if STATIC_HERO.exists():
        clean = remove_chroma_green(Image.open(STATIC_HERO), interior_key=False, mode="standard", despill=True)
        out = normalize_hero_sprite(clean, target_body_h=214, canvas_w=280, canvas_h=280, pad_bottom=8)
        reg("hero_lumine", save_png(out, "sprites/hero_lumine.png"))

    # 2. Selection Medallion (128x128 RGBA)
    if MEDALLION.exists():
        out = crop_connected_medallion(Image.open(MEDALLION), target_size=128, pad=4)
        reg("char_btn_lumine", save_png(out, "ui/char_btn_lumine.png"))

    # 3. Animation Sprite Sheets (6x3, 256x256/frame) + register in animations.json
    if ACTION_SHEET.exists():
        reg("anim_action", pack_lumine_sheet(ACTION_SHEET, 256, 256, 186.0, RES_ANIMS / "hero_lumine_sheet.png", set(range(6)), "hero_lumine"))
    if IDLE_18F_SHEET.exists():
        reg("anim_idle18", pack_lumine_sheet(IDLE_18F_SHEET, 256, 256, 186.0, RES_ANIMS / "hero_lumine_idle_18f_sheet.png", set(range(18)), "hero_lumine:idle18"))

    anim_json_path = RES_DATA / "animations.json"
    if anim_json_path.exists():
        anim_doc = json.loads(anim_json_path.read_text(encoding="utf-8"))
        anim_doc.setdefault("actors", {})["hero_lumine"] = {
            "texture": "images/anims/hero_lumine_sheet.png",
            "cols": 6,
            "rows": 3,
            "frameW": 256,
            "frameH": 256,
            "clips": {
                "idle": {
                    "texture": "images/anims/hero_lumine_idle_18f_sheet.png",
                    "cols": 6,
                    "rows": 3,
                    "frameW": 256,
                    "frameH": 256,
                    "start": 0,
                    "count": 18,
                    "fps": 12.0,
                    "loop": True,
                    "pingPong": False,
                },
                "attack": {"start": 6, "count": 6, "fps": 10.0, "loop": False, "pingPong": False, "hitFrame": 2},
                "cast":   {"start": 12, "count": 4, "fps": 7.5,  "loop": False, "pingPong": False},
                "hit":    {"start": 16, "count": 2, "fps": 6.0,  "loop": False, "pingPong": False},
            },
        }
        anim_json_path.write_text(json.dumps(anim_doc, indent=2, ensure_ascii=False), encoding="utf-8")
        print("[anim] Updated animations.json with hero_lumine")

    # 4. UI Sheet (4x2: 3 card frames, cost orb, energy orb bg/ring/swirl)
    if UI_SHEET.exists():
        ui = Image.open(UI_SHEET)
        # Keep only the largest connected opaque component for circular orb items to drop any neighboring card-frame sliver
        def keep_largest_component(rgba_img: Image.Image) -> Image.Image:
            arr = np.array(rgba_img.convert("RGBA"), dtype=np.uint8)
            h, w, _ = arr.shape
            mask = arr[..., 3] > 24
            visited = np.zeros((h, w), dtype=bool)
            best_pixels: List[Tuple[int, int]] = []
            for sy in range(h):
                for sx in range(w):
                    if not mask[sy, sx] or visited[sy, sx]:
                        continue
                    comp = []
                    q: deque = deque([(sy, sx)])
                    visited[sy, sx] = True
                    while q:
                        cy, cx = q.popleft()
                        comp.append((cy, cx))
                        for ny, nx in ((cy - 1, cx), (cy + 1, cx), (cy, cx - 1), (cy, cx + 1)):
                            if 0 <= ny < h and 0 <= nx < w and mask[ny, nx] and not visited[ny, nx]:
                                visited[ny, nx] = True
                                q.append((ny, nx))
                    if len(comp) > len(best_pixels):
                        best_pixels = comp
            if best_pixels:
                keep = np.zeros((h, w), dtype=bool)
                for py, px in best_pixels:
                    keep[py, px] = True
                arr[~keep, 3] = 0
            return Image.fromarray(arr, "RGBA")

        ui_cells = slice_grid_valley_aware(ui, 4, 2, "green")
        for name, idx in (
            ("card_frame_lumine_attack", 0),
            ("card_frame_lumine_skill",  1),
            ("card_frame_lumine_power",  2),
        ):
            clean = remove_chroma_green(ui_cells[idx], interior_key=False, mode="frame", despill=True)
            cutout = punch_card_art_window(clean)
            out = fit_contain_rgba(cutout, 240, 330, pad=2)
            reg(name, save_png(out, f"cards/{name}.png"))

        orb_clean = keep_largest_component(remove_chroma_green(ui_cells[3], interior_key=False, mode="standard", despill=True))
        reg("cost_orb_lumine", save_png(fit_contain_rgba(orb_clean, 62, 62, pad=2), "cards/cost_orb_lumine.png"))

        for rel, idx, intr in (
            ("ui/energy_orb_lumine_bg.png",    4, False),
            ("ui/energy_orb_lumine_ring.png",  5, True),
            ("ui/energy_orb_lumine_swirl.png", 6, True),
        ):
            clean = keep_largest_component(remove_chroma_green(ui_cells[idx], interior_key=intr, mode="standard", despill=True))
            reg(Path(rel).stem, save_png(fit_contain_rgba(clean, 112, 112, pad=2), rel))

    # 5. Card Art Sheets 1..4 (48 unique 200x140 RGB illustrations)
    sheets = [
        (CARD_SHEET_1, [
            "art_lumine_strike", "art_lumine_defend", "art_lumine_flowfire", "art_lumine_palm_vortex",
            "art_lumine_abundant_amulet", "art_lumine_sourcewater", "art_lumine_starfell_meteor", "art_lumine_frostpierce",
            "art_lumine_gust_surge", "art_lumine_slitting_wind", "art_lumine_second_wind", "art_lumine_raging_vortex",
        ]),
        (CARD_SHEET_2, [
            "art_lumine_starfell_sword", "art_lumine_wake_of_earth", "art_lumine_rockslide", "art_lumine_unstable_lava",
            "art_lumine_everlasting_rock", "art_lumine_lightning_blade", "art_lumine_bellowing_thunder", "art_lumine_foreign_thundershock",
            "art_lumine_violet_vehemence", "art_lumine_world_shaker", "art_lumine_swift_thunder", "art_lumine_resounding_roar",
        ]),
        (CARD_SHEET_3, [
            "art_lumine_razorgrass", "art_lumine_surgent_manifestation", "art_lumine_foreign_fieldcleaver", "art_lumine_verdant_overgrowth",
            "art_lumine_luxuriant_glebe", "art_lumine_pure_lotus", "art_lumine_aquacrest_saber", "art_lumine_rising_waters",
            "art_lumine_foreign_stream", "art_lumine_spotless_waters", "art_lumine_clear_waters", "art_lumine_surging_spring",
        ]),
        (CARD_SHEET_4, [
            "art_lumine_plains_scorcher", "art_lumine_blazing_threshold", "art_lumine_embers_unspent", "art_lumine_eternal_flame",
            "art_lumine_starfire_spark", "art_lumine_raging_blaze", "art_lumine_ice_fog_piercer", "art_lumine_frostbound_javelin",
            "art_lumine_foreign_frostglint", "art_lumine_winter_icicle", "art_lumine_lucent_ice", "art_lumine_eternal_ice_coffin",
        ]),
    ]
    for path, names in sheets:
        if not path.exists():
            print(f"[warn] Missing card sheet: {path}")
            continue
        im = Image.open(path)
        for i, name in enumerate(names):
            r, c = divmod(i, 4)
            cell = find_divider_cropped(im, 4, 3, c, r, trim_frac=0.020)
            out = fit_cover(cell, 200, 140)
            reg(name, save_png(out, f"cards/{name}.png"))

    # Optional Card Sheet 5 (if generated later)
    sheet5_hits = sorted(ART_DIR.glob("*sheet_5*.jpg")) + sorted(ART_DIR.glob("*constellation*.jpg")) + sorted(ART_DIR.glob("*universal*.jpg"))
    sheet5_names = [
        "art_lumine_elemental_resonance", "art_lumine_dull_blade", "art_lumine_dual_resonance", "art_lumine_mastery_study",
        "art_lumine_chain_reaction", "art_lumine_abyssal_poise", "art_lumine_primordial_power", "art_lumine_seven_convergence",
        "art_lumine_descension_sword", "art_lumine_astral_resonance", "art_lumine_twin_starlight", "art_lumine_constellation_awaken",
    ]
    if sheet5_hits:
        im = Image.open(sheet5_hits[-1])
        for i, name in enumerate(sheet5_names):
            r, c = divmod(i, 4)
            cell = find_divider_cropped(im, 4, 3, c, r, trim_frac=0.020)
            reg(name, save_png(fit_cover(cell, 200, 140), f"cards/{name}.png"))
        print(f"[card5] Sliced {sheet5_hits[-1].name}")

    # 6. Power Icons (4x3 magenta if present, else high-DPI supersampled fallback)
    power_names = [
        "pyro", "hydro", "cryo", "electro",
        "dendro", "anemo", "geo", "quicken",
        "frozen", "burning", "mastery", "freeze_immune",
    ]
    power_sheet_hits = sorted(ART_DIR.glob("*power*icon*.jpg")) + sorted(ART_DIR.glob("*element*icon*.jpg")) + sorted(ART_DIR.glob("*status*icon*.jpg"))
    if power_sheet_hits:
        im = Image.open(power_sheet_hits[-1])
        for i, pname in enumerate(power_names):
            r, c = divmod(i, 4)
            cell = find_grid_cell(im, 4, 3, c, r, trim_px=2)
            clean = remove_chroma_magenta(cell, interior_key=True)
            reg(f"pw_{pname}", save_png(fit_contain_rgba(clean, 64, 64, pad=2), f"powers/power_elem_{pname}.png"))
        print(f"[powers] Sliced Banana 3 sheet: {power_sheet_hits[-1].name}")
    else:
        for pname in power_names:
            out = draw_supersampled_power_icon(pname, 64)
            reg(f"pw_{pname}", save_png(out, f"powers/power_elem_{pname}.png"))
        print("[powers] Exported high-DPI supersampled elemental icons (fallback)")

    # 7. Relic Icons (3x3 magenta if present, else high-DPI supersampled fallback)
    relic_specs = [
        ("statue_resonance",        (168, 198, 224), (88, 232, 204),  "monolith"),
        ("astral_seven_prism",      (246, 206, 112), (146, 212, 255), "prism"),
        ("dull_blade_sheath",       (196, 204, 216), (236, 196, 98),  "blade"),
        ("adventurer_pocket_watch", (228, 182, 76),  (88, 232, 168),  "watch"),
        ("viridescent_chime",       (84, 224, 182),  (196, 255, 238), "chime"),
        ("wanderer_troupe_tome",    (76, 146, 228),  (246, 212, 108), "tome"),
        ("primordial_prism",        (246, 176, 236), (132, 234, 255), "prism"),
        ("serenitea_charm",         (236, 192, 92),  (98, 212, 192),  "teapot"),
        ("skyward_blade_relic",     (128, 212, 255), (255, 226, 138), "blade"),
    ]
    relic_sheet_hits = sorted(ART_DIR.glob("*relic*icon*.jpg")) + sorted(ART_DIR.glob("*relic*sheet*.jpg")) + sorted(ART_DIR.glob("traveler_relics*.jpg"))
    if relic_sheet_hits:
        im = Image.open(relic_sheet_hits[-1])
        for i, (rname, _, _, _) in enumerate(relic_specs):
            r, c = divmod(i, 3)
            cell = find_grid_cell(im, 3, 3, c, r, trim_px=2)
            clean = remove_chroma_magenta(cell, interior_key=True)
            reg(f"rl_{rname[:8]}", save_png(fit_contain_rgba(clean, 64, 64, pad=2), f"relics/relic_{rname}.png"))
        print(f"[relics] Sliced Banana 3 sheet: {relic_sheet_hits[-1].name}")
    else:
        for rname, ca, cb, motif in relic_specs:
            out = draw_supersampled_relic_icon(rname, ca, cb, motif, 64)
            reg(f"rl_{rname[:8]}", save_png(out, f"relics/relic_{rname}.png"))
        print("[relics] Exported high-DPI supersampled relic icons (fallback)")

    build_qa_sheet(qa)
    print(f"[DONE] Exported {len(qa)} Lumine art assets total.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
