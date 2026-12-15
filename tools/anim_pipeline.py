import argparse
import json
import sys
from pathlib import Path
from typing import Dict, List, Optional, Tuple

import numpy as np
from PIL import Image, ImageDraw

ROOT = Path(r"e:\testspire2")
TOOLS_DIR = ROOT / "tools"
if str(TOOLS_DIR) not in sys.path:
    sys.path.insert(0, str(TOOLS_DIR))

from remaster_pipeline import _auto_chroma_bg  # noqa: E402

RES_IMAGES = ROOT / "Resources" / "images"
RES_ANIMS = RES_IMAGES / "anims"
RES_DATA = ROOT / "Resources" / "data"
QA_DIR = ROOT / "build-win32" / "remaster_raw" / "qa"
ANIM_JSON_PATH = RES_DATA / "animations.json"
PROGRESS_PATH = ROOT / "build-win32" / "remaster_raw" / "anim_progress.json"


ACTOR_SPECS: List[Dict[str, object]] = [
    {"key": "hero_ironclad",               "sheet": "anim_hero_ironclad",               "chroma": "green",          "frame_w": 256, "frame_h": 256, "target_h": 184},
    {"key": "hero_silent",                 "sheet": "anim_hero_silent",                 "chroma": "magenta_strict", "frame_w": 256, "frame_h": 256, "target_h": 182},
    {"key": "hero_necrobinder",            "sheet": "anim_hero_necrobinder",            "chroma": "green",          "frame_w": 256, "frame_h": 256, "target_h": 182},
    {"key": "hero_regent",                 "sheet": "anim_hero_regent",                 "chroma": "magenta_strict", "frame_w": 256, "frame_h": 256, "target_h": 186},
    {"key": "summon_osty",                 "sheet": "anim_summon_osty",                 "chroma": "green",          "frame_w": 224, "frame_h": 224, "target_h": 152},
    {"key": "enemy_jawworm",               "sheet": "anim_enemy_jawworm",               "chroma": "magenta_strict", "frame_w": 256, "frame_h": 256, "target_h": 168},
    {"key": "enemy_cultist",               "sheet": "anim_enemy_cultist",               "chroma": "green",          "frame_w": 256, "frame_h": 256, "target_h": 178},
    {"key": "enemy_vine_shambler",         "sheet": "anim_enemy_vine_shambler",         "chroma": "magenta_strict", "frame_w": 256, "frame_h": 256, "target_h": 188},
    {"key": "enemy_crab_spider",           "sheet": "anim_enemy_crab_spider",           "chroma": "green",          "frame_w": 256, "frame_h": 256, "target_h": 172},
    {"key": "enemy_gremlin_nob",           "sheet": "anim_enemy_gremlin_nob",           "chroma": "green",          "frame_w": 288, "frame_h": 288, "target_h": 218},
    {"key": "enemy_boss_slime",            "sheet": "anim_enemy_boss_slime",            "chroma": "magenta_strict", "frame_w": 320, "frame_h": 300, "target_h": 230},
    {"key": "enemy_boss_guardian",         "sheet": "anim_enemy_boss_guardian",         "chroma": "green",          "frame_w": 320, "frame_h": 300, "target_h": 234},
    {"key": "enemy_boss_hexaghost",        "sheet": "anim_enemy_boss_hexaghost",        "chroma": "green",          "frame_w": 320, "frame_h": 300, "target_h": 232},
    {"key": "enemy_boss_ceremonial_beast", "sheet": "anim_enemy_boss_ceremonial_beast", "chroma": "magenta_strict", "frame_w": 320, "frame_h": 300, "target_h": 232},
    {"key": "enemy_boss_kin_priest",       "sheet": "anim_enemy_boss_kin_priest",       "chroma": "green",          "frame_w": 320, "frame_h": 300, "target_h": 232},
    {"key": "enemy_boss_waterfall_giant",  "sheet": "anim_enemy_boss_waterfall_giant",  "chroma": "magenta_strict", "frame_w": 320, "frame_h": 300, "target_h": 234},
]

CLIP_18F_SPECS: List[Dict[str, object]] = [
    {
        "actor": "hero_regent",
        "clip": "idle",
        "sheet": "anim_hero_regent_idle_18f",
        "chroma": "magenta_strict",
        "frame_w": 256,
        "frame_h": 256,
        "target_h": 186,
        "fps": 12.0,
        "loop": True,
        "hit_frame": -1,
        "lock_center": True,
    },
    {
        "actor": "hero_regent",
        "clip": "attack",
        "sheet": "anim_hero_regent_attack_18f",
        "chroma": "magenta_strict",
        "frame_w": 256,
        "frame_h": 256,
        "target_h": 186,
        "fps": 24.0,
        "loop": False,
        "hit_frame": 8,
        "lock_center": False,
    },
]

VFX_SHEET_SPECS: List[Dict[str, object]] = [
    {
        "sheet": "anim_vfx_slashes_3x6",
        "rows": ["vfx_slash_fire", "vfx_slash_poison", "vfx_slash_necro"],
        "frame_w": 224,
        "frame_h": 224,
        "fps": 18.0,
    },
    {
        "sheet": "anim_vfx_impacts_3x6",
        "rows": ["vfx_slash_astral", "vfx_shield_ward", "vfx_monster_claw"],
        "frame_w": 224,
        "frame_h": 224,
        "fps": 18.0,
    },
]


def _foreground_density_mask(rgb: np.ndarray, bg_mode: str) -> np.ndarray:
    r = rgb[..., 0].astype(np.float32)
    g = rgb[..., 1].astype(np.float32)
    b = rgb[..., 2].astype(np.float32)
    if bg_mode == "black":
        return np.maximum(np.maximum(r, g), b) > 18.0
    if bg_mode == "green":
        dom = g - np.maximum(r, b)
        return ~((dom > 36.0) & (g > 85.0))
    # magenta / magenta_strict
    dom = np.minimum(r, b) - g
    return ~((dom > 40.0) & (r > 95.0) & (b > 95.0) & (np.abs(r - b) < 75.0))


def slice_grid_valley_aware(img: Image.Image, cols: int, rows: int, bg_mode: str) -> List[Image.Image]:
    rgb = np.array(img.convert("RGB"))
    h, w, _ = rgb.shape
    fg = _foreground_density_mask(rgb, bg_mode)
    col_sums = fg.sum(axis=0)
    row_sums = fg.sum(axis=1)

    xs = [0]
    win_x = max(8, int(round(w * 0.055)))
    for c in range(1, cols):
        nom = int(round(c * w / cols))
        a = max(xs[-1] + 24, nom - win_x)
        b = min(w - 24, nom + win_x)
        if b > a:
            best = a + int(np.argmin(col_sums[a:b]))
            xs.append(best)
        else:
            xs.append(nom)
    xs.append(w)

    ys = [0]
    win_y = max(8, int(round(h * 0.055)))
    for r in range(1, rows):
        nom = int(round(r * h / rows))
        a = max(ys[-1] + 24, nom - win_y)
        b = min(h - 24, nom + win_y)
        if b > a:
            best = a + int(np.argmin(row_sums[a:b]))
            ys.append(best)
        else:
            ys.append(nom)
    ys.append(h)

    cells: List[Image.Image] = []
    for r in range(rows):
        for c in range(cols):
            x0, x1 = xs[c], xs[c + 1]
            y0, y1 = ys[r], ys[r + 1]
            mx = max(2, int(round((x1 - x0) * 0.015)))
            my = max(2, int(round((y1 - y0) * 0.015)))
            cells.append(img.crop((x0 + mx, y0 + my, max(x0 + mx + 8, x1 - mx), max(y0 + my + 8, y1 - my))))
    return cells


def _pack_actor_grid(
    raw_path: Path,
    chroma: str,
    fw: int,
    fh: int,
    target_h: float,
    out_sheet: Path,
    qa_path: Path,
    lock_center_indices: set[int],
    label: str,
) -> List[float]:
    cols, rows = 6, 3
    raw = Image.open(raw_path).convert("RGBA")
    cells = slice_grid_valley_aware(raw, cols, rows, chroma)

    extracted: List[Tuple[Image.Image, Tuple[int, int, int, int], float, float]] = []
    ref_heights: List[float] = []
    max_raw_w = 1.0
    max_raw_h = 1.0
    coverages: List[float] = []

    for idx, cell in enumerate(cells):
        arr = np.array(cell)
        keyed, _ = _auto_chroma_bg(arr, chroma)
        alpha = keyed[..., 3]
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
            bw = float(x1 - x0)
            bh = float(y1 - y0)
            max_raw_w = max(max_raw_w, bw)
            max_raw_h = max(max_raw_h, bh)
            if not lock_center_indices or idx in lock_center_indices:
                ref_heights.append(bh)
        extracted.append((Image.fromarray(keyed, "RGBA"), bbox, cx, float(cell.width)))

    med_ref_h = float(np.median(ref_heights)) if ref_heights else max_raw_h
    scale = min(
        target_h / max(1.0, med_ref_h),
        (fw - 16.0) / max(1.0, max_raw_w),
        (fh - 20.0) / max(1.0, max_raw_h),
    )

    sheet = Image.new("RGBA", (cols * fw, rows * fh), (0, 0, 0, 0))
    baseline_pad = 8
    qa = Image.new("RGBA", (cols * fw, rows * fh), (22, 26, 36, 255))
    qa_draw = ImageDraw.Draw(qa)

    for idx, (rgba, bbox, cx_cell, cell_w) in enumerate(extracted):
        r = idx // cols
        c = idx % cols
        ox = c * fw
        oy = r * fh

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

        if (r + c) % 2 == 0:
            qa_draw.rectangle([ox, oy, ox + fw - 1, oy + fh - 1], fill=(30, 35, 48, 255))
        qa.paste(resized, (ox + paste_x, oy + paste_y), resized)
        qa_draw.line([ox, oy + fh - baseline_pad, ox + fw, oy + fh - baseline_pad], fill=(80, 220, 120, 160), width=1)
        qa_draw.rectangle([ox, oy, ox + fw - 1, oy + fh - 1], outline=(70, 75, 95, 255), width=1)

    RES_ANIMS.mkdir(parents=True, exist_ok=True)
    QA_DIR.mkdir(parents=True, exist_ok=True)
    sheet.save(out_sheet, "PNG")
    qa.convert("RGB").save(qa_path, "PNG")

    flagged = [f"f{i}({cov:.1f}%)" for i, cov in enumerate(coverages) if cov < 6.0 or cov > 92.0]
    print(f"[anim_pipeline] {label}: saved {out_sheet.name} ({sheet.width}x{sheet.height}), "
          f"alpha range {min(coverages):.1f}%..{max(coverages):.1f}%, flagged={flagged or 'none'}")
    return coverages


def extract_actor_sheet(raw_path: Path, spec: Dict[str, object]) -> Optional[Dict[str, object]]:
    key = str(spec["key"])
    fw = int(spec["frame_w"])
    fh = int(spec["frame_h"])
    out_sheet = RES_ANIMS / f"{key}_sheet.png"
    qa_path = QA_DIR / f"qa_anim_{key}.png"
    _pack_actor_grid(
        raw_path,
        str(spec["chroma"]),
        fw,
        fh,
        float(spec["target_h"]),
        out_sheet,
        qa_path,
        lock_center_indices=set(range(6)),
        label=key,
    )

    return {
        "texture": f"images/anims/{key}_sheet.png",
        "cols": 6,
        "rows": 3,
        "frameW": fw,
        "frameH": fh,
        "clips": {
            "idle":   {"start": 0,  "count": 6, "fps": 4.0,  "loop": True,  "pingPong": False},
            "attack": {"start": 6,  "count": 6, "fps": 10.0, "loop": False, "pingPong": False, "hitFrame": 2},
            "cast":   {"start": 12, "count": 4, "fps": 7.5,  "loop": False, "pingPong": False},
            "hit":    {"start": 16, "count": 2, "fps": 6.0,  "loop": False, "pingPong": False},
        },
    }


def extract_actor_clip_18f(raw_path: Path, spec: Dict[str, object]) -> Dict[str, object]:
    actor = str(spec["actor"])
    clip = str(spec["clip"])
    fw = int(spec["frame_w"])
    fh = int(spec["frame_h"])
    out_name = f"{actor}_{clip}_18f_sheet.png"
    out_sheet = RES_ANIMS / out_name
    qa_path = QA_DIR / f"qa_anim_{actor}_{clip}_18f.png"
    lock_set = set(range(18)) if bool(spec.get("lock_center", True)) else set()
    _pack_actor_grid(
        raw_path,
        str(spec["chroma"]),
        fw,
        fh,
        float(spec["target_h"]),
        out_sheet,
        qa_path,
        lock_center_indices=lock_set,
        label=f"{actor}:{clip}(18f)",
    )
    clip_meta: Dict[str, object] = {
        "texture": f"images/anims/{out_name}",
        "cols": 6,
        "rows": 3,
        "frameW": fw,
        "frameH": fh,
        "start": 0,
        "count": 18,
        "fps": float(spec["fps"]),
        "loop": bool(spec["loop"]),
        "pingPong": False,
    }
    if int(spec.get("hit_frame", -1)) >= 0:
        clip_meta["hitFrame"] = int(spec["hit_frame"])
    return clip_meta


def extract_vfx_sheet(raw_path: Path, spec: Dict[str, object]) -> Dict[str, Dict[str, object]]:
    row_keys: List[str] = list(spec["rows"])  # type: ignore[arg-type]
    fw = int(spec["frame_w"])
    fh = int(spec["frame_h"])
    fps = float(spec["fps"])
    cols = 6
    rows = len(row_keys)

    raw = Image.open(raw_path).convert("RGB")
    cells = slice_grid_valley_aware(raw, cols, rows, "black")
    RES_ANIMS.mkdir(parents=True, exist_ok=True)
    QA_DIR.mkdir(parents=True, exist_ok=True)

    result: Dict[str, Dict[str, object]] = {}
    qa_sheet = Image.new("RGB", (cols * fw, rows * fh), (12, 14, 20))
    qa_draw = ImageDraw.Draw(qa_sheet)

    for r, vkey in enumerate(row_keys):
        strip = Image.new("RGBA", (cols * fw, fh), (0, 0, 0, 0))
        covs: List[float] = []
        for c in range(cols):
            cell = cells[r * cols + c]
            rgb = np.array(cell, dtype=np.float32)
            peak = np.max(rgb, axis=-1)
            # Clean near-black backdrop while keeping glowing additive pixels crisp
            alpha = np.clip((peak - 14.0) * 1.18, 0.0, 255.0).astype(np.uint8)
            rgb_clean = np.where(peak[..., None] > 14.0, rgb, 0.0)
            rgba_arr = np.zeros((cell.height, cell.width, 4), dtype=np.uint8)
            rgba_arr[..., :3] = np.clip(rgb_clean, 0, 255).astype(np.uint8)
            rgba_arr[..., 3] = alpha
            covs.append(float((alpha > 20).mean()) * 100.0)

            im = Image.fromarray(rgba_arr, "RGBA").resize((fw, fh), Image.Resampling.LANCZOS)
            strip.paste(im, (c * fw, 0), im)
            qa_sheet.paste(im.convert("RGB"), (c * fw, r * fh))
            qa_draw.rectangle([c * fw, r * fh, (c + 1) * fw - 1, (r + 1) * fh - 1], outline=(80, 85, 110), width=1)

        out_path = RES_ANIMS / f"{vkey}_sheet.png"
        strip.save(out_path, "PNG")
        print(f"[anim_pipeline] {vkey}: saved {out_path.name} ({strip.width}x{strip.height}), "
              f"alpha {min(covs):.1f}%..{max(covs):.1f}%")
        result[vkey] = {
            "texture": f"images/anims/{vkey}_sheet.png",
            "cols": cols,
            "rows": 1,
            "frameW": fw,
            "frameH": fh,
            "fps": fps,
            "count": cols,
            "additive": True,
        }

    qa_sheet.save(QA_DIR / f"qa_{spec['sheet']}.png", "PNG")
    return result


def cmd_build(brain_dir: Path) -> None:
    RES_DATA.mkdir(parents=True, exist_ok=True)
    RES_ANIMS.mkdir(parents=True, exist_ok=True)

    actors_meta: Dict[str, object] = {}
    vfx_meta: Dict[str, object] = {}
    completed_sheets: List[str] = []
    missing_sheets: List[str] = []

    for spec in ACTOR_SPECS:
        sheet_prefix = str(spec["sheet"])
        hits = sorted(brain_dir.glob(f"{sheet_prefix}_[0-9]*.jpg"))
        if not hits:
            missing_sheets.append(sheet_prefix)
            continue
        meta = extract_actor_sheet(hits[-1], spec)
        if meta:
            actors_meta[str(spec["key"])] = meta
            completed_sheets.append(hits[-1].name)

    for cspec in CLIP_18F_SPECS:
        sheet_prefix = str(cspec["sheet"])
        hits = sorted(brain_dir.glob(f"{sheet_prefix}_[0-9]*.jpg"))
        if not hits:
            missing_sheets.append(sheet_prefix)
            continue
        clip_meta = extract_actor_clip_18f(hits[-1], cspec)
        actor_key = str(cspec["actor"])
        clip_name = str(cspec["clip"])
        if actor_key not in actors_meta:
            actors_meta[actor_key] = {
                "texture": clip_meta["texture"],
                "cols": clip_meta["cols"],
                "rows": clip_meta["rows"],
                "frameW": clip_meta["frameW"],
                "frameH": clip_meta["frameH"],
                "clips": {},
            }
        actors_meta[actor_key]["clips"][clip_name] = clip_meta  # type: ignore[index]
        completed_sheets.append(hits[-1].name)

    for vspec in VFX_SHEET_SPECS:
        sheet_prefix = str(vspec["sheet"])
        hits = sorted(brain_dir.glob(f"{sheet_prefix}_[0-9]*.jpg"))
        if not hits:
            missing_sheets.append(sheet_prefix)
            continue
        vfx_meta.update(extract_vfx_sheet(hits[-1], vspec))
        completed_sheets.append(hits[-1].name)

    anim_doc = {"actors": actors_meta, "vfx": vfx_meta}
    ANIM_JSON_PATH.write_text(json.dumps(anim_doc, indent=2, ensure_ascii=False), encoding="utf-8")

    progress = {
        "status": "completed" if not missing_sheets else ("partial_quota" if completed_sheets else "quota_blocked"),
        "actors_animated": sorted(actors_meta.keys()),
        "vfx_animated": sorted(vfx_meta.keys()),
        "completed_raw_sheets": completed_sheets,
        "remaining_sheets": missing_sheets,
    }
    PROGRESS_PATH.parent.mkdir(parents=True, exist_ok=True)
    PROGRESS_PATH.write_text(json.dumps(progress, indent=2, ensure_ascii=False), encoding="utf-8")
    print(f"[anim_pipeline] Wrote {ANIM_JSON_PATH} (actors={len(actors_meta)}, vfx={len(vfx_meta)})")
    print(f"[anim_pipeline] Progress: {PROGRESS_PATH} (remaining={len(missing_sheets)})")


def main() -> None:
    parser = argparse.ArgumentParser()
    sub = parser.add_subparsers(dest="cmd", required=True)
    b = sub.add_parser("build")
    b.add_argument("--brain-dir", required=True)
    args = parser.parse_args()
    if args.cmd == "build":
        cmd_build(Path(args.brain_dir))


if __name__ == "__main__":
    main()
