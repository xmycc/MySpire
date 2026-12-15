#!/usr/bin/env python3
"""
High-contrast, bold-charcoal hand-inked dark-fantasy procedural art fallback generator
for expansion sprites, relics, powers, events, boss map stamps, and 36 cards when Nano Banana 3
image-generation quota is temporarily exhausted.

Every generated asset is rendered 2x supersampled with dark charcoal outlines (#18141c),
stylized 3-step shading, and subtle painterly grain sampled from existing Nano Banana materials.
"""

from __future__ import annotations

import math
from pathlib import Path
from typing import Dict, List, Optional, Tuple

import numpy as np
from PIL import Image, ImageDraw, ImageFilter

INK = (24, 18, 28, 255)
INK_SEPIA = (36, 26, 18)


def _aa_downscale(im2x: Image.Image, w: int, h: int) -> Image.Image:
    return im2x.resize((w, h), Image.Resampling.LANCZOS)


def _radial_glow(canvas: Image.Image, cx: float, cy: float, radius: float, rgb: Tuple[int, int, int], alpha: int = 135) -> None:
    overlay = Image.new("RGBA", canvas.size, (0, 0, 0, 0))
    d = ImageDraw.Draw(overlay)
    for step in range(5, 0, -1):
        r = radius * (step / 5.0)
        a = int(alpha * (1.0 - (step - 1) / 5.0) * 0.55)
        d.ellipse([cx - r, cy - r, cx + r, cy + r], fill=(*rgb, a))
    canvas.alpha_composite(overlay)


def _poly(d: ImageDraw.ImageDraw, pts: List[Tuple[float, float]], fill, outline=INK, width: int = 6) -> None:
    d.polygon(pts, fill=fill)
    if outline is not None and width > 0:
        d.line(pts + [pts[0]], fill=outline, width=width, joint="curve")


def _star_pts(cx: float, cy: float, r_outer: float, r_inner: float, n: int = 5, rot: float = -math.pi / 2) -> List[Tuple[float, float]]:
    pts = []
    for i in range(n * 2):
        r = r_outer if i % 2 == 0 else r_inner
        ang = rot + i * math.pi / n
        pts.append((cx + r * math.cos(ang), cy + r * math.sin(ang)))
    return pts


def _grain_bg(w: int, h: int, c_top: Tuple[int, int, int], c_bot: Tuple[int, int, int], tex_path: Optional[Path] = None) -> Image.Image:
    y = np.linspace(0.0, 1.0, h, dtype=np.float32)[:, None, None]
    top = np.array(c_top, dtype=np.float32)[None, None, :]
    bot = np.array(c_bot, dtype=np.float32)[None, None, :]
    arr = top * (1.0 - y) + bot * y
    if tex_path and tex_path.exists():
        tex = np.array(Image.open(tex_path).convert("RGB").resize((w, h), Image.Resampling.BILINEAR), dtype=np.float32)
        lum = (0.299 * tex[..., 0] + 0.587 * tex[..., 1] + 0.114 * tex[..., 2]) / 255.0 - 0.5
        arr = np.clip(arr + lum[..., None] * 48.0, 0, 255)
    return Image.fromarray(arr.astype(np.uint8), "RGB").convert("RGBA")


def _draw_skull(d: ImageDraw.ImageDraw, cx: float, cy: float, s: float, fill=(228, 220, 206, 255), eye=(170, 90, 255, 255)) -> None:
    d.ellipse([cx - 0.72 * s, cy - 0.85 * s, cx + 0.72 * s, cy + 0.35 * s], fill=fill, outline=INK, width=max(3, int(0.09 * s)))
    d.rounded_rectangle([cx - 0.42 * s, cy + 0.15 * s, cx + 0.42 * s, cy + 0.72 * s], radius=max(2, int(0.1 * s)), fill=fill, outline=INK, width=max(3, int(0.08 * s)))
    for side in (-1, 1):
        d.ellipse([cx + side * 0.28 * s - 0.16 * s, cy - 0.25 * s - 0.16 * s,
                   cx + side * 0.28 * s + 0.16 * s, cy - 0.25 * s + 0.16 * s], fill=eye, outline=INK, width=max(2, int(0.06 * s)))
    _poly(d, [(cx, cy - 0.02 * s), (cx - 0.10 * s, cy + 0.18 * s), (cx + 0.10 * s, cy + 0.18 * s)], INK, outline=None, width=0)


def _draw_sword(d: ImageDraw.ImageDraw, cx: float, cy: float, length: float, angle_deg: float, blade_col=(186, 224, 255, 255), hilt_col=(228, 182, 74, 255)) -> None:
    rad = math.radians(angle_deg)
    ux, uy = math.cos(rad), math.sin(rad)
    px, py = -uy, ux
    tip = (cx + ux * length * 0.55, cy + uy * length * 0.55)
    base = (cx - ux * length * 0.18, cy - uy * length * 0.18)
    bw = length * 0.085
    pts = [
        tip,
        (cx + ux * length * 0.38 + px * bw, cy + uy * length * 0.38 + py * bw),
        (base[0] + px * bw * 0.85, base[1] + py * bw * 0.85),
        (base[0] - px * bw * 0.85, base[1] - py * bw * 0.85),
        (cx + ux * length * 0.38 - px * bw, cy + uy * length * 0.38 - py * bw),
    ]
    _poly(d, pts, blade_col, INK, max(3, int(length * 0.03)))
    g1 = (base[0] + px * bw * 2.4, base[1] + py * bw * 2.4)
    g2 = (base[0] - px * bw * 2.4, base[1] - py * bw * 2.4)
    d.line([g1, g2], fill=INK, width=max(6, int(length * 0.075)))
    d.line([g1, g2], fill=hilt_col, width=max(3, int(length * 0.045)))
    pom = (cx - ux * length * 0.42, cy - uy * length * 0.42)
    d.line([base, pom], fill=INK, width=max(5, int(length * 0.06)))
    d.line([base, pom], fill=(112, 72, 54, 255), width=max(3, int(length * 0.035)))
    r = length * 0.055
    d.ellipse([pom[0] - r, pom[1] - r, pom[0] + r, pom[1] + r], fill=hilt_col, outline=INK, width=max(2, int(length * 0.02)))


def _draw_shield(d: ImageDraw.ImageDraw, cx: float, cy: float, s: float, rim=(176, 184, 198, 255), body=(76, 98, 146, 255)) -> None:
    pts = [
        (cx - 0.72 * s, cy - 0.65 * s),
        (cx, cy - 0.82 * s),
        (cx + 0.72 * s, cy - 0.65 * s),
        (cx + 0.64 * s, cy + 0.18 * s),
        (cx, cy + 0.88 * s),
        (cx - 0.64 * s, cy + 0.18 * s),
    ]
    _poly(d, pts, rim, INK, max(4, int(0.08 * s)))
    inner = [(cx + (x - cx) * 0.78, cy + (y - cy) * 0.78) for x, y in pts]
    _poly(d, inner, body, INK, max(2, int(0.05 * s)))


def render_char_crest(hero_sprite_path: Path, accent_rgb: Tuple[int, int, int], w: int = 128, h: int = 128) -> Image.Image:
    im = Image.new("RGBA", (w * 2, h * 2), (0, 0, 0, 0))
    cx, cy = w, h
    d = ImageDraw.Draw(im)
    r_out = int(w * 0.88)
    r_in = int(w * 0.70)
    d.ellipse([cx - r_out, cy - r_out, cx + r_out, cy + r_out], fill=(78, 82, 96, 255), outline=INK, width=8)
    d.ellipse([cx - r_in - 8, cy - r_in - 8, cx + r_in + 8, cy + r_in + 8], fill=(*accent_rgb, 255), outline=INK, width=5)
    d.ellipse([cx - r_in, cy - r_in, cx + r_in, cy + r_in], fill=(24, 20, 34, 255), outline=INK, width=4)
    if hero_sprite_path.exists():
        hero = Image.open(hero_sprite_path).convert("RGBA")
        alpha_bbox = hero.split()[-1].getbbox()
        if alpha_bbox:
            hero = hero.crop(alpha_bbox)
        hw, hh = hero.size
        # Focus on head + chest bust cleanly inside medallion
        side = int(min(hw * 0.72, hh * 0.48))
        cx_h = hw // 2
        bust = hero.crop((max(0, cx_h - side // 2), 0, min(hw, cx_h + side // 2), min(hh, side))).resize(
            (int(r_in * 1.95), int(r_in * 1.95)), Image.Resampling.LANCZOS
        )
        mask = Image.new("L", (w * 2, h * 2), 0)
        ImageDraw.Draw(mask).ellipse([cx - r_in + 4, cy - r_in + 4, cx + r_in - 4, cy + r_in - 4], fill=255)
        portrait_layer = Image.new("RGBA", (w * 2, h * 2), (0, 0, 0, 0))
        portrait_layer.paste(bust, (cx - bust.width // 2, cy - bust.height // 2), bust)
        portrait_layer.putalpha(Image.fromarray(np.minimum(np.array(portrait_layer.split()[-1]), np.array(mask)), "L"))
        im.alpha_composite(portrait_layer)
    return _aa_downscale(im, w, h)


def render_monster_sprite(key: str, w: int, h: int) -> Image.Image:
    im = Image.new("RGBA", (w * 2, h * 2), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    cx, bottom = w, int(h * 1.88)
    scale = min(w, h) * 0.82

    if key == "enemy_crab_spider":
        _radial_glow(im, cx, bottom - scale * 0.9, scale * 0.9, (48, 210, 215), 90)
        for sx in (-1, 1):
            for leg in range(3):
                ly = bottom - scale * (0.45 + leg * 0.2)
                pts = [(cx + sx * scale * 0.45, ly), (cx + sx * scale * (0.95 + leg * 0.08), ly - scale * 0.22), (cx + sx * scale * (1.05 + leg * 0.06), bottom - 4)]
                d.line(pts, fill=INK, width=16, joint="curve")
                d.line(pts, fill=(138, 62, 68, 255), width=9, joint="curve")
        _poly(d, [(cx - scale * 0.68, bottom - scale * 0.35), (cx - scale * 0.78, bottom - scale * 0.92),
                  (cx, bottom - scale * 1.25), (cx + scale * 0.75, bottom - scale * 0.90), (cx + scale * 0.65, bottom - scale * 0.35)],
              (164, 58, 64, 255), INK, 10)
        _poly(d, [(cx - scale * 0.85, bottom - scale * 0.75), (cx - scale * 1.18, bottom - scale * 1.15), (cx - scale * 0.75, bottom - scale * 1.25), (cx - scale * 0.58, bottom - scale * 0.85)],
              (214, 96, 76, 255), INK, 8)
        d.ellipse([cx - scale * 0.44, bottom - scale * 0.86, cx - scale * 0.22, bottom - scale * 0.64], fill=(92, 245, 255, 255), outline=INK, width=5)
        d.ellipse([cx - scale * 0.14, bottom - scale * 0.84, cx + scale * 0.08, bottom - scale * 0.62], fill=(92, 245, 255, 255), outline=INK, width=5)

    elif key == "enemy_seapunk":
        _radial_glow(im, cx, bottom - scale * 1.0, scale * 0.85, (64, 180, 140), 80)
        _poly(d, [(cx - scale * 0.45, bottom), (cx - scale * 0.36, bottom - scale * 1.25), (cx + scale * 0.36, bottom - scale * 1.25), (cx + scale * 0.48, bottom)],
              (52, 92, 104, 255), INK, 9)
        d.ellipse([cx - scale * 0.38, bottom - scale * 1.75, cx + scale * 0.34, bottom - scale * 1.05], fill=(88, 146, 134, 255), outline=INK, width=8)
        _poly(d, [(cx - scale * 0.48, bottom - scale * 1.38), (cx - scale * 0.1, bottom - scale * 1.98), (cx + scale * 0.45, bottom - scale * 1.52)], (146, 82, 54, 255), INK, 7)
        d.ellipse([cx - scale * 0.25, bottom - scale * 1.48, cx - scale * 0.08, bottom - scale * 1.30], fill=(255, 206, 62, 255), outline=INK, width=4)
        _draw_sword(d, cx - scale * 0.72, bottom - scale * 0.96, scale * 1.15, -135, blade_col=(168, 128, 98, 255), hilt_col=(188, 152, 74, 255))

    elif key == "enemy_byrdonis":
        _radial_glow(im, cx, bottom - scale * 1.05, scale * 1.0, (226, 168, 72), 90)
        # Wide spread armored wings
        _poly(d, [(cx, bottom - scale * 1.0), (cx - scale * 1.12, bottom - scale * 1.85), (cx - scale * 0.86, bottom - scale * 0.95)], (132, 150, 168, 255), INK, 9)
        _poly(d, [(cx, bottom - scale * 1.0), (cx + scale * 1.12, bottom - scale * 1.75), (cx + scale * 0.88, bottom - scale * 0.85)], (98, 114, 134, 255), INK, 9)
        d.ellipse([cx - scale * 0.48, bottom - scale * 1.45, cx + scale * 0.48, bottom - scale * 0.35], fill=(182, 136, 66, 255), outline=INK, width=9)
        _poly(d, [(cx - scale * 0.34, bottom - scale * 1.45), (cx - scale * 0.95, bottom - scale * 1.42), (cx - scale * 0.42, bottom - scale * 1.12)], (236, 198, 92, 255), INK, 7)
        d.ellipse([cx - scale * 0.34, bottom - scale * 1.44, cx - scale * 0.16, bottom - scale * 1.26], fill=(255, 78, 52, 255), outline=INK, width=4)

    elif key == "enemy_coral_swarm":
        _radial_glow(im, cx, bottom - scale * 0.95, scale * 1.0, (72, 232, 192), 95)
        spikes = [(-0.75, 1.15), (-0.42, 1.75), (0.0, 1.92), (0.44, 1.68), (0.78, 1.10)]
        for ox, sy in spikes:
            _poly(d, [(cx + (ox - 0.18) * scale, bottom - scale * 0.15), (cx + ox * scale, bottom - scale * sy), (cx + (ox + 0.18) * scale, bottom - scale * 0.15)],
                  (216, 86, 114, 255) if ox != 0 else (238, 112, 132, 255), INK, 8)
        d.ellipse([cx - scale * 0.52, bottom - scale * 0.92, cx + scale * 0.52, bottom - scale * 0.18], fill=(64, 154, 144, 255), outline=INK, width=8)
        for ex in (-0.25, 0.12):
            d.ellipse([cx + ex * scale, bottom - scale * 0.72, cx + (ex + 0.18) * scale, bottom - scale * 0.54], fill=(168, 255, 128, 255), outline=INK, width=4)

    elif key == "enemy_kin_follower":
        _radial_glow(im, cx, bottom - scale * 0.95, scale * 0.75, (196, 56, 72), 75)
        _poly(d, [(cx - scale * 0.52, bottom), (cx - scale * 0.34, bottom - scale * 1.42), (cx + scale * 0.34, bottom - scale * 1.42), (cx + scale * 0.52, bottom)],
              (124, 34, 48, 255), INK, 8)
        _draw_skull(d, cx - scale * 0.04, bottom - scale * 1.45, scale * 0.38, fill=(232, 218, 194, 255), eye=(255, 76, 62, 255))
        _draw_sword(d, cx - scale * 0.62, bottom - scale * 0.92, scale * 0.95, -142)

    elif key == "enemy_boss_kin_priest":
        _radial_glow(im, cx, bottom - scale * 1.15, scale * 1.05, (230, 66, 86), 115)
        _poly(d, [(cx - scale * 0.68, bottom), (cx - scale * 0.44, bottom - scale * 1.56), (cx + scale * 0.44, bottom - scale * 1.56), (cx + scale * 0.72, bottom)],
              (148, 28, 44, 255), INK, 10)
        _poly(d, [(cx - scale * 0.56, bottom - scale * 1.25), (cx - scale * 0.84, bottom - scale * 1.65), (cx - scale * 0.25, bottom - scale * 1.48)], (232, 186, 82, 255), INK, 7)
        _poly(d, [(cx + scale * 0.56, bottom - scale * 1.25), (cx + scale * 0.84, bottom - scale * 1.65), (cx + scale * 0.25, bottom - scale * 1.48)], (232, 186, 82, 255), INK, 7)
        _draw_skull(d, cx, bottom - scale * 1.52, scale * 0.42, fill=(238, 224, 198, 255), eye=(255, 196, 68, 255))
        d.line([(cx - scale * 0.68, bottom), (cx - scale * 0.68, bottom - scale * 1.82)], fill=INK, width=14)
        d.line([(cx - scale * 0.68, bottom), (cx - scale * 0.68, bottom - scale * 1.82)], fill=(214, 168, 72, 255), width=7)
        d.ellipse([cx - scale * 0.88, bottom - scale * 2.02, cx - scale * 0.48, bottom - scale * 1.62], fill=(255, 76, 88, 255), outline=INK, width=7)

    elif key == "enemy_boss_ceremonial_beast":
        _radial_glow(im, cx, bottom - scale * 1.05, scale * 1.15, (238, 138, 48), 115)
        for sx in (-1, 1):
            _poly(d, [(cx + sx * scale * 0.24, bottom - scale * 1.55), (cx + sx * scale * 0.88, bottom - scale * 2.05), (cx + sx * scale * 0.42, bottom - scale * 1.38)],
                  (228, 212, 178, 255), INK, 9)
        _poly(d, [(cx - scale * 0.86, bottom - scale * 0.28), (cx - scale * 0.72, bottom - scale * 1.35), (cx + scale * 0.78, bottom - scale * 1.42), (cx + scale * 0.86, bottom - scale * 0.28)],
              (86, 72, 68, 255), INK, 11)
        _poly(d, [(cx - scale * 0.92, bottom - scale * 0.75), (cx - scale * 0.56, bottom - scale * 1.55), (cx + scale * 0.14, bottom - scale * 1.48), (cx - scale * 0.18, bottom - scale * 0.62)],
              (186, 52, 48, 255), INK, 9)
        d.ellipse([cx - scale * 0.74, bottom - scale * 1.24, cx - scale * 0.50, bottom - scale * 1.02], fill=(255, 198, 56, 255), outline=INK, width=5)

    elif key == "enemy_boss_waterfall_giant":
        _radial_glow(im, cx, bottom - scale * 1.05, scale * 1.15, (92, 212, 255), 115)
        # Venting steam pipes
        for sx in (-0.64, 0.48):
            d.rounded_rectangle([cx + sx * scale, bottom - scale * 1.88, cx + (sx + 0.18) * scale, bottom - scale * 1.32], radius=8, fill=(172, 152, 108, 255), outline=INK, width=8)
            d.ellipse([cx + (sx - 0.12) * scale, bottom - scale * 2.10, cx + (sx + 0.30) * scale, bottom - scale * 1.78], fill=(214, 246, 255, 215), outline=INK, width=4)
        _poly(d, [(cx - scale * 0.84, bottom), (cx - scale * 0.94, bottom - scale * 1.36), (cx, bottom - scale * 1.62), (cx + scale * 0.94, bottom - scale * 1.36), (cx + scale * 0.84, bottom)],
              (96, 112, 126, 255), INK, 11)
        # Waterfall chest core
        _poly(d, [(cx - scale * 0.34, bottom - scale * 1.12), (cx + scale * 0.34, bottom - scale * 1.12), (cx + scale * 0.44, bottom - scale * 0.12), (cx - scale * 0.44, bottom - scale * 0.12)],
              (76, 188, 240, 255), INK, 6)
        for ex in (-0.28, 0.08):
            d.ellipse([cx + ex * scale, bottom - scale * 1.42, cx + (ex + 0.20) * scale, bottom - scale * 1.24], fill=(142, 248, 255, 255), outline=INK, width=5)

    return _aa_downscale(im, w, h)


def render_event_scene(ev_key: str, bg_sample: Optional[Path] = None, w: int = 360, h: int = 360) -> Image.Image:
    palettes = {
        "event_brain_leech":       ((18, 24, 48), (10, 12, 24), (72, 210, 255)),
        "event_tea_master":        ((24, 34, 30), (14, 18, 20), (168, 232, 148)),
        "event_room_full_of_cheese": ((42, 30, 14), (18, 12, 8), (246, 198, 68)),
        "event_byrdonis_nest":     ((36, 26, 18), (14, 18, 14), (240, 180, 72)),
        "event_aroma_of_chaos":    ((34, 20, 48), (14, 12, 24), (198, 126, 255)),
        "event_tablet_of_truth":   ((22, 26, 36), (10, 14, 18), (124, 224, 210)),
    }
    c1, c2, glow = palettes.get(ev_key, ((28, 22, 34), (12, 10, 18), (220, 170, 80)))
    im = _grain_bg(w * 2, h * 2, c1, c2, bg_sample)
    cx, cy = w, h
    _radial_glow(im, cx, cy, w * 0.72, glow, 130)
    d = ImageDraw.Draw(im)

    if ev_key == "event_brain_leech":
        d.arc([cx - 190, cy - 150, cx + 190, cy + 170], 20, 290, fill=INK, width=62)
        d.arc([cx - 190, cy - 150, cx + 190, cy + 170], 20, 290, fill=(72, 196, 248, 255), width=44)
        d.ellipse([cx - 110, cy - 140, cx + 110, cy + 80], fill=(104, 222, 255, 255), outline=INK, width=10)
    elif ev_key == "event_tea_master":
        _poly(d, [(cx - 140, cy + 200), (cx - 75, cy - 140), (cx + 75, cy - 140), (cx + 140, cy + 200)], (64, 88, 72, 255), INK, 10)
        d.ellipse([cx - 65, cy - 220, cx + 65, cy - 80], fill=(42, 58, 48, 255), outline=INK, width=9)
        d.chord([cx - 90, cy + 20, cx + 90, cy + 160], 0, 180, fill=(224, 196, 134, 255), outline=INK, width=9)
    elif ev_key == "event_room_full_of_cheese":
        for ox, oy, r in [(-110, 90, 95), (90, 105, 88), (0, -40, 105)]:
            d.ellipse([cx + ox - r, cy + oy - r, cx + ox + r, cy + oy + r], fill=(242, 190, 58, 255), outline=INK, width=9)
            d.ellipse([cx + ox - 20, cy + oy - 18, cx + ox + 12, cy + oy + 14], fill=(192, 136, 28, 255), outline=INK, width=4)
    elif ev_key == "event_byrdonis_nest":
        d.ellipse([cx - 210, cy - 20, cx + 210, cy + 170], fill=(112, 82, 48, 255), outline=INK, width=10)
        d.ellipse([cx - 105, cy - 115, cx + 5, cy + 35], fill=(238, 218, 168, 255), outline=INK, width=8)
        d.ellipse([cx + 10, cy - 95, cx + 110, cy + 45], fill=(246, 196, 86, 255), outline=INK, width=8)
    elif ev_key == "event_aroma_of_chaos":
        for sx in (-120, 120):
            d.ellipse([cx + sx - 55, cy + 40, cx + sx + 55, cy + 140], fill=(196, 152, 68, 255), outline=INK, width=8)
            d.arc([cx + sx - 70, cy - 180, cx + sx + 70, cy + 40], 110, 320, fill=(204, 132, 255, 215), width=26)
    elif ev_key == "event_tablet_of_truth":
        _poly(d, [(cx - 140, cy + 180), (cx - 110, cy - 220), (cx + 110, cy - 220), (cx + 140, cy + 180)], (96, 104, 118, 255), INK, 10)
        d.chord([cx - 125, cy + 30, cx + 125, cy + 170], 180, 360, fill=(196, 72, 132, 255), outline=INK, width=8)
        d.rounded_rectangle([cx - 32, cy + 95, cx + 32, cy + 190], radius=10, fill=(234, 218, 188, 255), outline=INK, width=7)

    return _aa_downscale(im, w, h).convert("RGB")


def render_relic_icon(key: str, w: int = 64, h: int = 64) -> Image.Image:
    im = Image.new("RGBA", (w * 2, h * 2), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    cx, cy, s = w, h, w * 0.62

    if key == "relic_bound_phylactery":
        _radial_glow(im, cx, cy, s * 1.1, (186, 108, 255), 115)
        _poly(d, _star_pts(cx, cy, s * 0.9, s * 0.65, 6), (112, 86, 156, 255), INK, 6)
        _draw_skull(d, cx, cy, s * 0.45, fill=(234, 224, 210, 255), eye=(196, 112, 255, 255))
    elif key == "relic_crown_of_stars":
        _radial_glow(im, cx, cy, s * 1.1, (98, 206, 255), 115)
        _poly(d, [(cx - s * 0.8, cy + s * 0.45), (cx - s * 0.9, cy - s * 0.45), (cx - s * 0.35, cy - s * 0.05),
                  (cx, cy - s * 0.78), (cx + s * 0.35, cy - s * 0.05), (cx + s * 0.9, cy - s * 0.45), (cx + s * 0.8, cy + s * 0.45)],
              (238, 194, 72, 255), INK, 6)
        d.ellipse([cx - 10, cy - 8, cx + 10, cy + 12], fill=(96, 224, 255, 255), outline=INK, width=4)
    elif key == "relic_bag_of_preparation":
        d.ellipse([cx - s * 0.68, cy - s * 0.38, cx + s * 0.68, cy + s * 0.78], fill=(142, 92, 54, 255), outline=INK, width=6)
        _poly(d, [(cx - s * 0.35, cy - s * 0.32), (cx - s * 0.48, cy - s * 0.74), (cx + s * 0.48, cy - s * 0.74), (cx + s * 0.35, cy - s * 0.32)], (168, 114, 68, 255), INK, 5)
    elif key == "relic_blood_vial":
        _poly(d, [(cx - s * 0.24, cy - s * 0.78), (cx + s * 0.24, cy - s * 0.78), (cx + s * 0.16, cy - s * 0.38),
                  (cx + s * 0.48, cy + s * 0.25), (cx + s * 0.34, cy + s * 0.78), (cx - s * 0.34, cy + s * 0.78), (cx - s * 0.48, cy + s * 0.25), (cx - s * 0.16, cy - s * 0.38)],
              (218, 42, 54, 255), INK, 6)
    elif key == "relic_bronze_scales":
        for ox, oy, col in [(-14, -10, (198, 138, 66, 255)), (14, -10, (222, 162, 78, 255)), (0, 14, (238, 184, 92, 255))]:
            _poly(d, [(cx + ox, cy + oy - 22), (cx + ox + 20, cy + oy), (cx + ox, cy + oy + 24), (cx + ox - 20, cy + oy)], col, INK, 5)
    elif key == "relic_amethyst_aubergine":
        d.ellipse([cx - s * 0.48, cy - s * 0.36, cx + s * 0.48, cy + s * 0.78], fill=(142, 68, 208, 255), outline=INK, width=6)
        _poly(d, [(cx - s * 0.24, cy - s * 0.32), (cx, cy - s * 0.76), (cx + s * 0.24, cy - s * 0.32)], (72, 174, 94, 255), INK, 5)
    elif key == "relic_centennial_puzzle":
        _poly(d, [(cx - s * 0.7, cy - s * 0.1), (cx, cy - s * 0.75), (cx + s * 0.7, cy - s * 0.1), (cx + s * 0.55, cy + s * 0.65), (cx - s * 0.55, cy + s * 0.65)], (218, 162, 64, 255), INK, 6)
        d.ellipse([cx - 10, cy - 8, cx + 10, cy + 12], fill=(82, 224, 214, 255), outline=INK, width=4)
    elif key == "relic_bone_flute":
        d.line([(cx - s * 0.78, cy + s * 0.52), (cx + s * 0.78, cy - s * 0.52)], fill=INK, width=22)
        d.line([(cx - s * 0.78, cy + s * 0.52), (cx + s * 0.78, cy - s * 0.52)], fill=(232, 220, 194, 255), width=13)
        for t in (-0.3, 0.0, 0.3):
            d.ellipse([cx + t * s - 4, cy - t * s * 0.66 - 4, cx + t * s + 4, cy - t * s * 0.66 + 4], fill=INK)
    elif key == "relic_fencing_manual":
        d.rounded_rectangle([cx - s * 0.58, cy - s * 0.72, cx + s * 0.58, cy + s * 0.72], radius=8, fill=(56, 98, 168, 255), outline=INK, width=6)
        _draw_sword(d, cx, cy, s * 1.15, -45)
    elif key == "relic_book_repair_knife":
        _draw_sword(d, cx, cy, s * 1.45, -45, blade_col=(186, 128, 245, 255), hilt_col=(172, 122, 68, 255))
    elif key == "relic_beating_remnant":
        _poly(d, [(cx, cy + s * 0.72), (cx - s * 0.68, cy - s * 0.05), (cx - s * 0.42, cy - s * 0.65), (cx, cy - s * 0.32), (cx + s * 0.42, cy - s * 0.65), (cx + s * 0.68, cy - s * 0.05)],
              (198, 44, 68, 255), INK, 6)
    elif key == "relic_lunar_pastry":
        d.ellipse([cx - s * 0.72, cy - s * 0.72, cx + s * 0.72, cy + s * 0.72], fill=(236, 198, 92, 255), outline=INK, width=6)
        d.ellipse([cx - s * 0.15, cy - s * 0.72, cx + s * 0.75, cy + s * 0.42], fill=(0, 0, 0, 0))
    elif key == "relic_art_of_war":
        d.rounded_rectangle([cx - s * 0.62, cy - s * 0.72, cx + s * 0.62, cy + s * 0.72], radius=8, fill=(172, 46, 46, 255), outline=INK, width=6)
        d.line([(cx - s * 0.32, cy - s * 0.32), (cx + s * 0.32, cy + s * 0.32)], fill=(240, 200, 88, 255), width=8)
        d.line([(cx + s * 0.32, cy - s * 0.32), (cx - s * 0.32, cy + s * 0.32)], fill=(240, 200, 88, 255), width=8)
    elif key == "relic_chosen_cheese":
        _poly(d, [(cx - s * 0.78, cy + s * 0.45), (cx + s * 0.78, cy + s * 0.45), (cx + s * 0.65, cy - s * 0.55), (cx - s * 0.45, cy - s * 0.25)],
              (246, 198, 62, 255), INK, 6)
        d.ellipse([cx - 8, cy, cx + 10, cy + 16], fill=(188, 128, 24, 255), outline=INK, width=3)
    elif key == "relic_big_mushroom":
        d.rounded_rectangle([cx - s * 0.26, cy, cx + s * 0.26, cy + s * 0.74], radius=8, fill=(234, 218, 188, 255), outline=INK, width=6)
        d.chord([cx - s * 0.78, cy - s * 0.76, cx + s * 0.78, cy + s * 0.38], 180, 360, fill=(214, 62, 86, 255), outline=INK, width=6)
        d.ellipse([cx - 18, cy - 28, cx - 4, cy - 14], fill=(248, 240, 224, 255), outline=INK, width=3)
        d.ellipse([cx + 8, cy - 32, cx + 22, cy - 18], fill=(248, 240, 224, 255), outline=INK, width=3)

    return _aa_downscale(im, w, h)


def render_power_icon(key: str, w: int = 48, h: int = 48) -> Image.Image:
    im = Image.new("RGBA", (w * 2, h * 2), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    cx, cy, s = w, h, w * 0.66
    if key == "power_doom":
        _draw_skull(d, cx, cy, s * 0.85, fill=(198, 148, 248, 255), eye=(48, 16, 72, 255))
    elif key == "power_thorns":
        for ang in (-120, -90, -60):
            r = math.radians(ang)
            _poly(d, [(cx + math.cos(r) * s, cy + math.sin(r) * s), (cx - 12, cy + 18), (cx + 12, cy + 18)], (232, 164, 64, 255), INK, 5)
    elif key == "power_plow":
        _poly(d, [(cx - s, cy + s * 0.4), (cx + s * 0.2, cy - s * 0.8), (cx + s, cy + s * 0.6)], (228, 134, 58, 255), INK, 5)
    elif key == "power_ringing":
        d.ellipse([cx - s * 0.82, cy - s * 0.82, cx + s * 0.82, cy + s * 0.82], outline=(238, 86, 98, 255), width=9)
        d.line([(cx - 12, cy - 16), (cx + 14, cy + 16)], fill=(255, 198, 72, 255), width=8)
    elif key == "power_steam_eruption":
        d.ellipse([cx - s * 0.72, cy - s * 0.55, cx + s * 0.72, cy + s * 0.72], fill=(122, 222, 255, 255), outline=INK, width=5)
        _poly(d, [(cx, cy - s * 0.92), (cx - 12, cy - 10), (cx + 12, cy - 10)], (232, 248, 255, 255), INK, 4)
    elif key == "power_reanimate":
        d.ellipse([cx - s * 0.72, cy - s * 0.72, cx + s * 0.72, cy + s * 0.72], fill=(166, 108, 245, 255), outline=INK, width=5)
    elif key == "power_child_of_stars":
        _poly(d, _star_pts(cx, cy, s * 0.9, s * 0.42, 5), (108, 212, 255, 255), INK, 5)
    elif key == "power_seeking_edge":
        _draw_sword(d, cx, cy, s * 1.9, -45, blade_col=(148, 226, 255, 255), hilt_col=(240, 196, 76, 255))
    return _aa_downscale(im, w, h)


def render_map_boss_icon(key: str, w: int = 128, h: int = 128) -> Image.Image:
    im = Image.new("RGBA", (w * 2, h * 2), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    cx, cy = w, h
    ink_col = (*INK_SEPIA, 255)
    if key == "map_boss_ceremonial_beast":
        d.ellipse([cx - 68, cy - 42, cx + 68, cy + 72], outline=ink_col, width=12)
        d.line([(cx - 46, cy - 30), (cx - 94, cy - 92), (cx - 62, cy - 96)], fill=ink_col, width=12, joint="curve")
        d.line([(cx + 46, cy - 30), (cx + 94, cy - 92), (cx + 62, cy - 96)], fill=ink_col, width=12, joint="curve")
        d.ellipse([cx - 32, cy - 10, cx - 12, cy + 12], fill=ink_col)
        d.ellipse([cx + 12, cy - 10, cx + 32, cy + 12], fill=ink_col)
    elif key == "map_boss_kin_priest":
        d.polygon([(cx, cy - 96), (cx + 76, cy + 56), (cx - 76, cy + 56)], outline=ink_col, width=12)
        d.ellipse([cx - 34, cy - 30, cx + 34, cy + 36], outline=ink_col, width=10)
    else:  # waterfall_giant
        d.rounded_rectangle([cx - 74, cy - 72, cx + 74, cy + 72], radius=16, outline=ink_col, width=12)
        for ox in (-30, 0, 30):
            d.line([(cx + ox, cy - 28), (cx + ox, cy + 68)], fill=ink_col, width=10)
    return _aa_downscale(im, w, h)


def render_card_art(art_key: str, tex_card: Optional[Path] = None, w: int = 200, h: int = 140) -> Image.Image:
    is_reg = art_key in {
        "art_strike_reg", "art_defend_reg", "art_venerate", "art_falling_star",
        "art_sovereign_blade", "art_glow", "art_solar_strike", "art_gather_light",
        "art_star_forge", "art_astral_pulse", "art_reflect", "art_summon_forth",
        "art_comet", "art_royal_gamble", "art_child_of_stars", "art_seeking_edge",
        "art_conqueror", "art_big_bang",
    }
    if is_reg:
        im = _grain_bg(w * 2, h * 2, (20, 34, 72), (10, 16, 36), tex_card)
        glow_col = (108, 212, 255)
    else:
        im = _grain_bg(w * 2, h * 2, (48, 22, 74), (16, 10, 28), tex_card)
        glow_col = (188, 112, 255)

    cx, cy = w, h
    _radial_glow(im, cx, cy, 130, glow_col, 135)
    d = ImageDraw.Draw(im)

    if "strike" in art_key or art_key in ("art_defile", "art_unleash", "art_reap_doom"):
        col = (146, 228, 255, 255) if is_reg else (196, 128, 255, 255)
        _draw_sword(d, cx, cy, 210, -38, blade_col=col)
        d.arc([cx - 150, cy - 110, cx + 150, cy + 110], 190, 350, fill=(255, 226, 146, 240), width=14)
    elif "defend" in art_key or art_key in ("art_bodyguard", "art_pull_aggro", "art_grave_ward", "art_gather_light", "art_reflect"):
        body = (62, 122, 198, 255) if is_reg else (112, 68, 168, 255)
        _draw_shield(d, cx, cy, 102, body=body)
    elif "blade" in art_key or "forge" in art_key or art_key in ("art_conqueror", "art_seeking_edge", "art_summon_forth"):
        _draw_sword(d, cx, cy, 225, -52, blade_col=(188, 242, 255, 255), hilt_col=(244, 198, 78, 255))
        _poly(d, _star_pts(cx - 88, cy - 52, 26, 11, 4), (255, 228, 118, 255), INK, 4)
        _poly(d, _star_pts(cx + 88, cy + 36, 22, 9, 4), (118, 232, 255, 255), INK, 4)
    elif "star" in art_key or art_key in ("art_venerate", "art_glow", "art_comet", "art_astral_pulse", "art_royal_gamble", "art_big_bang"):
        _poly(d, _star_pts(cx, cy, 94, 40, 5), (126, 222, 255, 255), INK, 8)
        _poly(d, _star_pts(cx, cy, 52, 22, 5), (255, 226, 112, 255), INK, 5)
    elif "soul" in art_key or art_key in ("art_glimpse_beyond", "art_banshee_cry"):
        for ox, oy, r in [(-56, 16, 46), (56, -16, 42), (0, -4, 62)]:
            d.ellipse([cx + ox - r, cy + oy - r, cx + ox + r, cy + oy + r], fill=(142, 232, 245, 235), outline=INK, width=6)
    elif "doom" in art_key or art_key in ("art_no_escape", "art_end_of_days"):
        _draw_skull(d, cx, cy, 86, fill=(214, 178, 245, 255), eye=(255, 76, 118, 255))
    else:  # bones, reanimate, shards, legion
        _draw_skull(d, cx - 44, cy, 62, fill=(232, 220, 198, 255), eye=(184, 108, 255, 255))
        _draw_shield(d, cx + 46, cy + 6, 68, body=(114, 66, 152, 255))

    return _aa_downscale(im, w, h).convert("RGB")
