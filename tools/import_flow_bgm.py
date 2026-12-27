#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
Google Flow Music (Lyria) -> Game-Ready BGM Vorbis .ogg Importer.

Reads expected 18 tracks from Resources/audio/bgm_prompts.json and converts
downloaded .mp3/.wav/.m4a/.flac/.ogg/.opus files into:
  - 44.1 kHz stereo Vorbis .ogg in Resources/audio/bgm/<id>.ogg
  - Two-pass EBU R128 loudness normalization (default -14 LUFS, TP -1.5, LRA 11)
  - Optional seamless equal-power loop crossfade (for tracks with loop=true)
  - Automatic ffprobe verification

Examples:
  python tools/import_flow_bgm.py --list
  python tools/import_flow_bgm.py --id bgm_title --file D:\\Downloads\\title_lyria.mp3
  python tools/import_flow_bgm.py --scan-dir D:\\Downloads\\lyria_bgm --crossfade 1.5
  python tools/import_flow_bgm.py --scan-dir D:\\Downloads\\lyria_bgm --dry-run
"""

import argparse
import json
import re
import subprocess
import sys
from pathlib import Path
from typing import Dict, List, Optional, Tuple

sys.stdout.reconfigure(encoding="utf-8")

ROOT_DIR = Path(__file__).resolve().parent.parent
AUDIO_DIR = ROOT_DIR / "Resources" / "audio"
BGM_DIR = AUDIO_DIR / "bgm"
BGM_MANIFEST = AUDIO_DIR / "bgm_prompts.json"

SUPPORTED_EXTS = {".mp3", ".wav", ".m4a", ".flac", ".ogg", ".opus", ".aac"}


def load_tracks() -> List[dict]:
    data = json.loads(BGM_MANIFEST.read_text(encoding="utf-8"))
    return data["tracks"]


def ffprobe_info(path: Path) -> Optional[dict]:
    cmd = [
        "ffprobe", "-v", "error",
        "-show_entries", "format=duration,size:stream=codec_type,codec_name,sample_rate,channels",
        "-of", "json", str(path),
    ]
    res = subprocess.run(cmd, capture_output=True, text=True, encoding="utf-8", errors="replace")
    if res.returncode != 0:
        return None
    try:
        info = json.loads(res.stdout)
        streams = info.get("streams") or []
        audio_stream = next((s for s in streams if s.get("codec_type") == "audio"), streams[0] if streams else {})
        has_video = any(s.get("codec_type") == "video" for s in streams)
        fmt = info.get("format") or {}
        return {
            "codec": audio_stream.get("codec_name", ""),
            "sample_rate": int(audio_stream.get("sample_rate") or 0),
            "channels": int(audio_stream.get("channels") or 0),
            "duration": float(fmt.get("duration") or 0.0),
            "size": int(fmt.get("size") or 0),
            "has_video": has_video,
        }
    except Exception:
        return None


def normalize_token(s: str) -> str:
    return re.sub(r"[^a-z0-9]+", "_", s.lower()).strip("_")


def build_aliases(track: dict) -> List[str]:
    tid = track["id"]
    short = tid.removeprefix("bgm_")
    aliases = [tid, short]
    # Useful extra matching phrases for common Google Flow download filenames
    extra = {
        "bgm_title": ["dorian_cathedral", "dorian_rite", "title", "main_menu", "menu", "ashen_vault", "overture"],
        "bgm_lobby": ["lanternlit_hall", "lobby", "select", "character_select", "lantern"],
        "bgm_overgrowth": ["cursed_canopy", "overgrowth", "act1", "act_1", "forest"],
        "bgm_underdocks": ["abyssal_docks", "underdocks", "act2", "act_2", "docks"],
        "bgm_hive": ["chitin_pulse", "hive", "act3", "act_3"],
        "bgm_glory": ["golden_sanctuary", "glory", "act4", "act_4", "sanctuary"],
        "bgm_elite": ["apex_vanguard", "elite", "gauntlet"],
        "bgm_boss_overgrowth": ["primal_wrath", "boss_overgrowth", "boss_act1", "overgrowth_boss"],
        "bgm_boss_underdocks": ["iron_vault", "boss_underdocks", "boss_act2", "underdocks_boss"],
        "bgm_boss_hive": ["swarm_sovereign", "boss_hive", "boss_act3", "hive_boss"],
        "bgm_boss_glory": ["cathedral_requiem", "boss_glory", "boss_act4", "glory_boss", "final_boss"],
        "bgm_ancient": ["primordial_shrine", "ancient", "shrine", "altar"],
        "bgm_shop": ["the_curiosity_shop", "curiosity_shop", "shop", "merchant", "market"],
        "bgm_rest": ["resting_ember", "rest", "campfire", "camp"],
        "bgm_event": ["whispering_clockwork", "event", "mystery", "unknown"],
        "bgm_treasure": ["vault_of_light", "treasure", "chest", "vault"],
        "bgm_victory": ["dawnlight_fanfare", "victory", "win", "triumph", "fanfare"],
        "bgm_defeat": ["defeat", "gameover", "game_over", "loss"],
    }
    aliases.extend(extra.get(tid, []))
    # Sort longest first so boss_overgrowth beats overgrowth
    return sorted({normalize_token(a) for a in aliases}, key=len, reverse=True)


def match_file_to_track(path: Path, tracks: List[dict]) -> Optional[dict]:
    stem = normalize_token(path.stem)
    # 1. Exact ID match
    for tr in tracks:
        if stem == tr["id"] or stem == tr["id"].removeprefix("bgm_"):
            return tr
    # 2. Longest alias substring/token match (check boss tracks before normal act tracks)
    candidates: List[Tuple[int, dict]] = []
    for tr in tracks:
        for al in build_aliases(tr):
            if f"_{al}_" in f"_{stem}_" or stem.startswith(al + "_") or stem.endswith("_" + al):
                candidates.append((len(al), tr))
                break
    if not candidates:
        return None
    candidates.sort(key=lambda item: item[0], reverse=True)
    return candidates[0][1]


def list_tracks(tracks: List[dict]) -> int:
    print(f"Manifest: {BGM_MANIFEST} ({len(tracks)} tracks)")
    print(f"Target dir: {BGM_DIR}\n")
    hdr = f"{'ID':22s} | {'BPM':>3s} | {'KEY':24s} | {'LOOP':5s} | {'STATUS':10s} | {'DUR':>6s} | {'SIZE':>8s} | TITLE"
    print(hdr)
    print("-" * len(hdr))
    for tr in tracks:
        out_path = BGM_DIR / tr["filename"]
        if out_path.exists():
            info = ffprobe_info(out_path)
            if info:
                status = f"{info['codec']}".upper() if info["codec"] == "vorbis" else "INVALID"
                dur_s = f"{info['duration']:.1f}s"
                size_s = f"{info['size']/1024:.0f} KB"
            else:
                status, dur_s, size_s = "CORRUPT", "-", "-"
        else:
            status, dur_s, size_s = "MISSING", "-", "-"
        print(
            f"{tr['id']:22s} | {tr['bpm']:3d} | {tr['key']:24s} | "
            f"{str(tr['loop']):5s} | {status:10s} | {dur_s:>6s} | {size_s:>8s} | {tr['titleCn']}"
        )
    return 0


def build_ffmpeg_filter(duration: float, crossfade: float, lufs: float,
                        measured: Optional[dict] = None) -> Tuple[Optional[str], str]:
    """Return (filter_complex_or_None, loudnorm_filter)."""
    if measured and measured.get("input_i") not in (None, "-inf"):
        ln = (
            f"loudnorm=I={lufs}:TP=-1.5:LRA=11:"
            f"measured_I={measured['input_i']}:measured_TP={measured['input_tp']}:"
            f"measured_LRA={measured['input_lra']}:measured_thresh={measured['input_thresh']}:"
            f"offset={measured['target_offset']}:linear=true"
        )
    else:
        ln = f"loudnorm=I={lufs}:TP=-1.5:LRA=11"

    if crossfade > 0.0 and duration > crossfade * 2.5:
        split_at = duration - crossfade
        fc = (
            f"[0:a]aformat=sample_rates=44100:channel_layouts=stereo,asplit=2[a][b];"
            f"[a]atrim=start={split_at:.6f}:end={duration:.6f},asetpts=PTS-STARTPTS[tail];"
            f"[b]atrim=start=0:end={split_at:.6f},asetpts=PTS-STARTPTS[body];"
            f"[tail][body]acrossfade=d={crossfade:.4f}:c1=qsin:c2=qsin[xf];"
            f"[xf]{ln}[out]"
        )
        return fc, ln
    return None, ln


def measure_loudnorm(src: Path, lufs: float, crossfade: float, duration: float) -> Optional[dict]:
    fc, _ = build_ffmpeg_filter(duration, crossfade, lufs, measured=None)
    cmd = ["ffmpeg", "-y", "-hide_banner", "-i", str(src), "-vn"]
    if fc:
        fc_meas = fc.replace(f"loudnorm=I={lufs}:TP=-1.5:LRA=11", f"loudnorm=I={lufs}:TP=-1.5:LRA=11:print_format=json")
        cmd += ["-filter_complex", fc_meas, "-map", "[out]"]
    else:
        cmd += ["-map", "0:a:0", "-af", f"loudnorm=I={lufs}:TP=-1.5:LRA=11:print_format=json"]
    cmd += ["-f", "null", "-"]
    res = subprocess.run(cmd, capture_output=True, text=True, encoding="utf-8", errors="replace")
    if res.returncode != 0 or "input_i" not in res.stderr:
        return None
    try:
        jstart = res.stderr.rfind("{")
        jend = res.stderr.rfind("}") + 1
        return json.loads(res.stderr[jstart:jend])
    except Exception:
        return None


def import_one(src: Path, track: dict, crossfade: float, force_crossfade: bool,
               target_lufs: float, quality: int, dry_run: bool) -> bool:
    if not src.exists():
        print(f"[ERROR] Source file not found: {src}")
        return False

    info = ffprobe_info(src)
    if not info or info["duration"] <= 0.1:
        print(f"[ERROR] Cannot read audio stream from: {src}")
        return False

    should_xf = crossfade > 0.0 and (track.get("loop", True) or force_crossfade)
    eff_xf = crossfade if should_xf else 0.0
    if should_xf and info["duration"] <= eff_xf * 2.5:
        print(f"[WARN] {src.name} is short ({info['duration']:.2f}s); disabling crossfade ({eff_xf:.2f}s).")
        eff_xf = 0.0

    out_path = BGM_DIR / track["filename"]
    print(f"[IMPORT] {track['id']} <- {src.name} ({info['duration']:.2f}s, {info['codec']} {info['sample_rate']}Hz {info['channels']}ch)")
    print(f"         -> {out_path} | target={target_lufs:.1f} LUFS | crossfade={eff_xf:.2f}s | q={quality}")

    if dry_run:
        fc, ln = build_ffmpeg_filter(info["duration"], eff_xf, target_lufs, measured=None)
        if fc:
            print(f"         [DRY-RUN] filter_complex: {fc}")
        else:
            print(f"         [DRY-RUN] af: {ln}")
        return True

    BGM_DIR.mkdir(parents=True, exist_ok=True)
    measured = measure_loudnorm(src, target_lufs, eff_xf, info["duration"])
    fc, ln = build_ffmpeg_filter(info["duration"], eff_xf, target_lufs, measured=measured)

    cmd = ["ffmpeg", "-y", "-hide_banner", "-loglevel", "error", "-i", str(src), "-vn"]
    if fc:
        cmd += ["-filter_complex", fc, "-map", "[out]"]
    else:
        cmd += ["-map", "0:a:0", "-af", ln]
    cmd += ["-c:a", "libvorbis", "-ar", "44100", "-ac", "2", "-q:a", str(quality), str(out_path)]

    res = subprocess.run(cmd, capture_output=True, text=True, encoding="utf-8", errors="replace")
    if res.returncode != 0:
        print(f"[ERROR] ffmpeg failed for {track['id']}: {res.stderr}")
        return False

    out_info = ffprobe_info(out_path)
    if not out_info or out_info["codec"] != "vorbis" or out_info["sample_rate"] != 44100 or out_info.get("has_video"):
        print(f"[ERROR] Output verification failed for {out_path}: {out_info}")
        return False

    print(
        f"         [OK] {out_info['codec']} {out_info['sample_rate']}Hz {out_info['channels']}ch "
        f"| {out_info['duration']:.2f}s | {out_info['size']/1024:.1f} KB"
    )
    return True


def main() -> int:
    parser = argparse.ArgumentParser(description="Import Google Flow Music (Lyria) BGM tracks into Resources/audio/bgm/.")
    parser.add_argument("--list", action="store_true", help="List all 18 expected BGM IDs and current status.")
    parser.add_argument("--id", type=str, default="", help="Single target track ID (e.g. bgm_title).")
    parser.add_argument("--file", type=str, default="", help="Source audio file for --id.")
    parser.add_argument("--scan-dir", type=str, default="", help="Directory of downloaded Lyria audio files to auto-match.")
    parser.add_argument("--crossfade", type=float, default=1.5, help="Seamless loop crossfade seconds (default: 1.5; 0 disables).")
    parser.add_argument("--force-crossfade", action="store_true", help="Apply crossfade even to non-looping stingers.")
    parser.add_argument("--target-lufs", type=float, default=-14.0, help="Target integrated loudness in LUFS (default: -14.0).")
    parser.add_argument("--quality", type=int, default=5, help="libvorbis VBR quality 0-10 (default: 5).")
    parser.add_argument("--dry-run", action="store_true", help="Preview actions without modifying any output files.")
    args = parser.parse_args()

    tracks = load_tracks()
    track_map: Dict[str, dict] = {t["id"]: t for t in tracks}

    if args.list:
        return list_tracks(tracks)

    if args.id:
        if args.id not in track_map:
            print(f"[ERROR] Unknown track ID '{args.id}'. Use --list to see valid IDs.")
            return 1
        if not args.file:
            print("[ERROR] --file is required when using --id.")
            return 1
        ok = import_one(
            Path(args.file), track_map[args.id],
            crossfade=max(0.0, args.crossfade),
            force_crossfade=args.force_crossfade,
            target_lufs=args.target_lufs,
            quality=args.quality,
            dry_run=args.dry_run,
        )
        return 0 if ok else 1

    if args.scan_dir:
        scan = Path(args.scan_dir)
        if not scan.is_dir():
            print(f"[ERROR] Not a directory: {scan}")
            return 1
        files = sorted(p for p in scan.iterdir() if p.is_file() and p.suffix.lower() in SUPPORTED_EXTS)
        if not files:
            print(f"[WARN] No supported audio files found in {scan}")
            return 0
        matched = 0
        failed = 0
        unmatched: List[str] = []
        used_ids = set()
        for f in files:
            tr = match_file_to_track(f, tracks)
            if not tr:
                unmatched.append(f.name)
                continue
            if tr["id"] in used_ids:
                print(f"[SKIP] Duplicate match for {tr['id']}: {f.name}")
                continue
            used_ids.add(tr["id"])
            matched += 1
            if not import_one(
                f, tr,
                crossfade=max(0.0, args.crossfade),
                force_crossfade=args.force_crossfade,
                target_lufs=args.target_lufs,
                quality=args.quality,
                dry_run=args.dry_run,
            ):
                failed += 1
        print(f"\n[SUMMARY] Matched: {matched} | Failed: {failed} | Unmatched: {len(unmatched)}")
        if unmatched:
            print(f"          Unmatched files: {', '.join(unmatched)}")
        return 0 if failed == 0 else 1

    parser.print_help()
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
