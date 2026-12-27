#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
Ashen Vault Soundscape — Procedural DSP SFX & Fallback BGM Generator.

Synthesizes:
  - 55 distinct, character-tailored SFX cues -> Resources/audio/sfx/<id>.ogg
  - 18 atmospheric dark-fantasy fallback BGM loops/stingers -> Resources/audio/bgm/<id>.ogg

All output files are 44.1 kHz Vorbis .ogg encoded via ffmpeg.
No .wav files are ever written into Resources/audio/.
"""

import argparse
import json
import math
import os
import subprocess
import sys
import tempfile
import wave
from pathlib import Path
from typing import Callable, Dict, List, Optional, Tuple

import numpy as np
from scipy import signal

sys.stdout.reconfigure(encoding="utf-8")

SR = 44100
ROOT_DIR = Path(__file__).resolve().parent.parent
AUDIO_DIR = ROOT_DIR / "Resources" / "audio"
SFX_DIR = AUDIO_DIR / "sfx"
BGM_DIR = AUDIO_DIR / "bgm"
SFX_MANIFEST = AUDIO_DIR / "sfx_prompts.json"
BGM_MANIFEST = AUDIO_DIR / "bgm_prompts.json"


# ---------------------------------------------------------------------------
# Core DSP Primitives
# ---------------------------------------------------------------------------

def db_to_lin(db: float) -> float:
    return 10.0 ** (db / 20.0)


def midi_to_hz(midi: float) -> float:
    return 440.0 * (2.0 ** ((midi - 69.0) / 12.0))


def ensure_stereo(x: np.ndarray) -> np.ndarray:
    if x.ndim == 1:
        return np.stack([x, x], axis=1)
    return x


def pan_mono(x: np.ndarray, pan: float) -> np.ndarray:
    """Equal-power pan from -1.0 (L) to +1.0 (R)."""
    pan = float(np.clip(pan, -1.0, 1.0))
    angle = (pan + 1.0) * (math.pi * 0.25)
    return np.stack([x * math.cos(angle), x * math.sin(angle)], axis=1)


def mix_into(dst: np.ndarray, src: np.ndarray, start_sample: int, gain: float = 1.0) -> None:
    if start_sample >= dst.shape[0] or src.shape[0] == 0:
        return
    if start_sample < 0:
        src = src[-start_sample:]
        start_sample = 0
    end = min(dst.shape[0], start_sample + src.shape[0])
    length = end - start_sample
    if length <= 0:
        return
    if dst.ndim == 2 and src.ndim == 1:
        dst[start_sample:end, 0] += src[:length] * gain
        dst[start_sample:end, 1] += src[:length] * gain
    elif dst.ndim == 1 and src.ndim == 2:
        dst[start_sample:end] += 0.5 * (src[:length, 0] + src[:length, 1]) * gain
    else:
        dst[start_sample:end] += src[:length] * gain


def nsamp(dur_sec: float) -> int:
    return max(1, int(round(dur_sec * SR)))


def time_axis(dur_sec: float) -> np.ndarray:
    n = nsamp(dur_sec)
    return np.arange(n, dtype=np.float64) / SR


def env_ad(n: int, attack_s: float, decay_s: float, curve: float = 2.0) -> np.ndarray:
    t = np.arange(n, dtype=np.float64) / SR
    env = np.ones(n, dtype=np.float64)
    if attack_s > 0:
        att = np.clip(t / attack_s, 0.0, 1.0)
    else:
        att = np.ones(n, dtype=np.float64)
    rel = np.clip((t - attack_s) / max(decay_s, 1e-4), 0.0, 1.0)
    env = att * ((1.0 - rel) ** curve)
    return env


def env_adsr(n: int, a: float, d: float, s: float, r: float) -> np.ndarray:
    dur = n / SR
    a = min(a, dur * 0.4)
    r = min(r, dur * 0.45)
    d = min(d, max(0.0, dur - a - r))
    s_dur = max(0.0, dur - a - d - r)
    na = max(1, int(round(a * SR))) if a > 0 else 0
    nd = max(1, int(round(d * SR))) if d > 0 else 0
    ns = max(0, int(round(s_dur * SR)))
    nr = max(1, n - na - nd - ns)
    parts = []
    if na > 0:
        parts.append(np.linspace(0.0, 1.0, na, endpoint=False))
    if nd > 0:
        parts.append(np.linspace(1.0, s, nd, endpoint=False))
    if ns > 0:
        parts.append(np.full(ns, s))
    if nr > 0:
        parts.append(np.linspace(s if (ns > 0 or nd > 0) else 1.0, 0.0, nr))
    out = np.concatenate(parts)
    if len(out) < n:
        out = np.pad(out, (0, n - len(out)))
    return out[:n]


def micro_fades(x: np.ndarray, fade_in_ms: float = 2.0, fade_out_ms: float = 6.0) -> np.ndarray:
    n = x.shape[0]
    fi = min(n // 2, max(1, int(round(fade_in_ms * 0.001 * SR))))
    fo = min(n // 2, max(1, int(round(fade_out_ms * 0.001 * SR))))
    out = x.copy()
    w_in = 0.5 - 0.5 * np.cos(np.linspace(0.0, math.pi, fi))
    w_out = 0.5 + 0.5 * np.cos(np.linspace(0.0, math.pi, fo))
    if out.ndim == 2:
        out[:fi] *= w_in[:, None]
        out[-fo:] *= w_out[:, None]
    else:
        out[:fi] *= w_in
        out[-fo:] *= w_out
    return out


def butter_filter(x: np.ndarray, kind: str, cutoff, order: int = 4) -> np.ndarray:
    nyq = 0.5 * SR
    if isinstance(cutoff, (tuple, list)):
        wn = [np.clip(c / nyq, 1e-4, 0.99) for c in cutoff]
    else:
        wn = float(np.clip(cutoff / nyq, 1e-4, 0.99))
    sos = signal.butter(order, wn, btype=kind, output="sos")
    return signal.sosfilt(sos, x, axis=0)


def pink_noise(n: int, rng: np.random.Generator) -> np.ndarray:
    white = rng.standard_normal(n)
    # Voss-style spectral 1/f shaping via FFT
    spec = np.fft.rfft(white)
    freqs = np.fft.rfftfreq(n, 1.0 / SR)
    scale = 1.0 / np.maximum(freqs, 20.0) ** 0.5
    scale[0] = 0.0
    out = np.fft.irfft(spec * scale, n=n)
    std = np.std(out) + 1e-9
    return out / std


def swept_bandpass(noise: np.ndarray, f_start: float, f_end: float, q: float = 2.5) -> np.ndarray:
    """Smooth time-varying resonant bandpass via chunked biquad crossfading."""
    n = len(noise)
    out = np.zeros(n, dtype=np.float64)
    hop = 256
    win_len = 512
    window = np.hanning(win_len)
    for pos in range(0, n, hop):
        end = min(n, pos + win_len)
        seg = noise[pos:end]
        if len(seg) < 16:
            break
        frac = pos / max(1, n - 1)
        fc = f_start * ((f_end / max(f_start, 1.0)) ** frac)
        fc = float(np.clip(fc, 60.0, SR * 0.44))
        bw = max(40.0, fc / q)
        lo = max(30.0, fc - 0.5 * bw)
        hi = min(SR * 0.47, fc + 0.5 * bw)
        if hi <= lo + 10.0:
            hi = min(SR * 0.47, lo + 20.0)
        sos = signal.butter(2, [lo / (0.5 * SR), hi / (0.5 * SR)], btype="band", output="sos")
        padded = np.pad(seg, (0, win_len - len(seg)))
        filt = signal.sosfilt(sos, padded) * window
        write_len = min(win_len, n - pos)
        out[pos:pos + write_len] += filt[:write_len]
    return out


def freq_sweep_osc(f_start: float, f_end: float, dur_s: float, shape: str = "sine", curve: str = "exp") -> np.ndarray:
    t = time_axis(dur_s)
    frac = t / max(dur_s, 1e-6)
    if curve == "exp":
        freqs = f_start * ((max(f_end, 1.0) / max(f_start, 1.0)) ** frac)
    else:
        freqs = f_start + (f_end - f_start) * frac
    phase = 2.0 * math.pi * np.cumsum(freqs) / SR
    if shape == "sine":
        return np.sin(phase)
    if shape == "tri":
        return (2.0 / math.pi) * np.arcsin(np.sin(phase))
    if shape == "saw":
        return 2.0 * ((phase / (2.0 * math.pi)) % 1.0) - 1.0
    if shape == "sq":
        return np.sign(np.sin(phase))
    return np.sin(phase)


def fm_tone(dur_s: float, carrier_hz: float, ratio: float, mod_idx: float, mod_decay: float = 0.25,
            amp_decay: float = 0.5, attack: float = 0.004) -> np.ndarray:
    t = time_axis(dur_s)
    mod_env = np.exp(-t / max(mod_decay, 1e-4))
    amp_env = (1.0 - np.exp(-t / max(attack, 1e-4))) * np.exp(-t / max(amp_decay, 1e-4))
    mod = np.sin(2.0 * math.pi * carrier_hz * ratio * t) * (mod_idx * mod_env)
    return np.sin(2.0 * math.pi * carrier_hz * t + mod) * amp_env


def modal_ping(dur_s: float, partials: List[Tuple[float, float, float]]) -> np.ndarray:
    """Sum of damped sinusoids: (freq_hz, amp, decay_tau_s)."""
    t = time_axis(dur_s)
    y = np.zeros_like(t)
    for f, a, tau in partials:
        if f < SR * 0.48:
            y += a * np.sin(2.0 * math.pi * f * t) * np.exp(-t / max(tau, 1e-4))
    return y


def soft_clip(x: np.ndarray, drive: float = 1.6) -> np.ndarray:
    return np.tanh(x * drive) / math.tanh(drive)


def simple_reverb(x: np.ndarray, wet: float = 0.25, decay: float = 0.45, size: float = 1.0) -> np.ndarray:
    """Fast stereo Schroeder-like algorithmic reverb with pre-computed impulse response convolution."""
    x_st = ensure_stereo(x)
    ir_len = int(SR * max(0.25, min(2.6, 1.4 * size)))
    t = np.arange(ir_len, dtype=np.float64) / SR
    rng = np.random.default_rng(1337)
    tau = max(0.08, decay * size * 0.65)
    env = np.exp(-t / tau)
    # Build smooth diffused stereo IR with gentle dark high-frequency rolloff
    ir_l = rng.standard_normal(ir_len) * env
    ir_r = rng.standard_normal(ir_len) * env
    # Subtle early reflections
    for delay_ms, g in [(11.3, 0.35), (19.7, 0.28), (31.1, 0.22), (47.3, 0.16)]:
        idx = int(delay_ms * size * 0.001 * SR)
        if idx < ir_len:
            ir_l[idx] += g
        idx2 = int((delay_ms + 3.7) * size * 0.001 * SR)
        if idx2 < ir_len:
            ir_r[idx2] += g * 0.92
    ir_l = butter_filter(ir_l, "low", 4600.0, order=2)
    ir_r = butter_filter(ir_r, "low", 4200.0, order=2)
    # Short fade-in on IR tail to avoid metallic onset
    fi = min(ir_len // 4, nsamp(0.008))
    ir_l[:fi] *= np.linspace(0.0, 1.0, fi)
    ir_r[:fi] *= np.linspace(0.0, 1.0, fi)
    norm = max(np.sqrt(np.sum(ir_l ** 2)), np.sqrt(np.sum(ir_r ** 2)), 1e-6)
    ir_l /= norm
    ir_r /= norm
    wl = signal.fftconvolve(x_st[:, 0], ir_l, mode="full")[:x_st.shape[0]]
    wr = signal.fftconvolve(x_st[:, 1], ir_r, mode="full")[:x_st.shape[0]]
    wet_sig = np.stack([wl, wr], axis=1)
    return x_st * (1.0 - wet * 0.45) + wet_sig * wet


def normalize_peak(x: np.ndarray, target_db: float = -6.0) -> np.ndarray:
    x = x - np.mean(x, axis=0, keepdims=True)
    peak = float(np.max(np.abs(x)))
    if peak < 1e-8:
        return x
    return x * (db_to_lin(target_db) / peak)


def normalize_rms_soft(x: np.ndarray, target_rms_db: float = -16.0, ceiling_db: float = -1.5) -> np.ndarray:
    x = x - np.mean(x, axis=0, keepdims=True)
    rms = float(np.sqrt(np.mean(x ** 2))) + 1e-9
    gain = db_to_lin(target_rms_db) / rms
    y = x * gain
    peak = float(np.max(np.abs(y)))
    ceil = db_to_lin(ceiling_db)
    if peak > ceil:
        y = np.tanh(y / ceil) * ceil
    return y


def write_wav_16bit(path: Path, data: np.ndarray) -> None:
    clipped = np.clip(data, -0.9999, 0.9999)
    pcm = (clipped * 32767.0).astype(np.int16)
    ch = 1 if pcm.ndim == 1 else pcm.shape[1]
    with wave.open(str(path), "wb") as wf:
        wf.setnchannels(ch)
        wf.setsampwidth(2)
        wf.setframerate(SR)
        wf.writeframes(pcm.tobytes())


def encode_ogg_from_array(data: np.ndarray, out_ogg: Path, tmp_dir: Path,
                          quality: int = 5, loudnorm_lufs: Optional[float] = None) -> None:
    out_ogg.parent.mkdir(parents=True, exist_ok=True)
    tmp_wav = tmp_dir / f"{out_ogg.stem}.wav"
    write_wav_16bit(tmp_wav, data)

    cmd = ["ffmpeg", "-y", "-hide_banner", "-loglevel", "error", "-i", str(tmp_wav)]
    if loudnorm_lufs is not None:
        # First pass measure for accurate -14 LUFS loudness even on 14-18s loops
        p1 = subprocess.run(
            ["ffmpeg", "-y", "-hide_banner", "-i", str(tmp_wav),
             "-af", f"loudnorm=I={loudnorm_lufs}:TP=-1.5:LRA=11:print_format=json",
             "-f", "null", "-"],
            capture_output=True, text=True, encoding="utf-8", errors="replace"
        )
        af = f"loudnorm=I={loudnorm_lufs}:TP=-1.5:LRA=11"
        if p1.returncode == 0 and "input_i" in p1.stderr:
            try:
                jstart = p1.stderr.rfind("{")
                jend = p1.stderr.rfind("}") + 1
                stats = json.loads(p1.stderr[jstart:jend])
                if stats.get("input_i") not in (None, "-inf"):
                    af = (
                        f"loudnorm=I={loudnorm_lufs}:TP=-1.5:LRA=11:"
                        f"measured_I={stats['input_i']}:measured_TP={stats['input_tp']}:"
                        f"measured_LRA={stats['input_lra']}:measured_thresh={stats['input_thresh']}:"
                        f"offset={stats['target_offset']}:linear=true"
                    )
            except Exception:
                pass
        cmd += ["-af", af]

    cmd += ["-c:a", "libvorbis", "-ar", str(SR), "-q:a", str(quality), str(out_ogg)]
    res = subprocess.run(cmd, capture_output=True, text=True, encoding="utf-8", errors="replace")
    if res.returncode != 0:
        raise RuntimeError(f"ffmpeg failed for {out_ogg.name}: {res.stderr}")
    if tmp_wav.exists():
        tmp_wav.unlink()


# ---------------------------------------------------------------------------
# 55 Tailored SFX Synthesizers
# ---------------------------------------------------------------------------

def build_sfx_generators() -> Dict[str, Callable[[np.random.Generator], np.ndarray]]:
    g: Dict[str, Callable[[np.random.Generator], np.ndarray]] = {}

    # ---------------- UI (8) ----------------
    def ui_click(rng):
        d = 0.075
        n = nsamp(d)
        tone = modal_ping(d, [(1420, 0.55, 0.014), (2680, 0.30, 0.009), (620, 0.45, 0.018)])
        nz = butter_filter(rng.standard_normal(n), "band", (1600, 5200), 3) * env_ad(n, 0.001, 0.018, 3.0)
        return micro_fades(tone + nz * 0.45, 0.8, 8.0)

    def ui_hover(rng):
        d = 0.045
        n = nsamp(d)
        nz = butter_filter(rng.standard_normal(n), "band", (2400, 5600), 3)
        win = np.hanning(n) ** 1.3
        tick = modal_ping(d, [(3600, 0.08, 0.007)])
        return micro_fades((nz * win * 0.45 + tick), 1.0, 6.0)

    def ui_open(rng):
        d = 0.26
        n = nsamp(d)
        whoosh = swept_bandpass(pink_noise(n, rng), 580, 2900, 2.2) * env_adsr(n, 0.03, 0.08, 0.4, 0.12)
        chime = modal_ping(d, [(587.33, 0.26, 0.11), (880.0, 0.22, 0.13), (1760.0, 0.09, 0.09)])
        clasp = modal_ping(0.05, [(2100, 0.25, 0.012), (410, 0.2, 0.015)])
        out = pan_mono(whoosh * 0.65, -0.1) + pan_mono(chime * 0.55, 0.12)
        mix_into(out, clasp, nsamp(0.02), 0.55)
        return micro_fades(simple_reverb(out, 0.16, 0.25, 0.6), 2, 18)

    def ui_close(rng):
        d = 0.21
        n = nsamp(d)
        whoosh = swept_bandpass(pink_noise(n, rng), 2500, 420, 2.0) * env_ad(n, 0.015, 0.17, 2.0)
        thud = freq_sweep_osc(165, 88, 0.09, "sine") * env_ad(nsamp(0.09), 0.002, 0.08, 2.5)
        out = ensure_stereo(whoosh * 0.7)
        mix_into(out, thud, nsamp(0.11), 0.75)
        return micro_fades(simple_reverb(out, 0.12, 0.2, 0.5), 2, 16)

    def ui_error(rng):
        d = 0.24
        n = nsamp(d)
        out = np.zeros(n)
        for start in (0.0, 0.105):
            seg_d = 0.11
            sn = int(SR * seg_d)
            t = time_axis(seg_d)
            sig = (np.sin(2 * math.pi * 196 * t) + 0.85 * np.sin(2 * math.pi * 208 * t) +
                   0.35 * np.sin(2 * math.pi * 392 * t))
            sig = butter_filter(soft_clip(sig * 0.7, 1.5), "low", 920, 3) * env_ad(sn, 0.005, 0.10, 2.2)
            mix_into(out, sig, int(start * SR), 0.75)
        return micro_fades(out, 2, 12)

    def ui_gold(rng):
        d = 0.42
        n = nsamp(d)
        out = np.zeros((n, 2))
        hits = [(0.0, 0.9, -0.35, 1.0), (0.068, 1.08, 0.28, 0.9), (0.145, 0.96, -0.12, 0.78), (0.22, 1.15, 0.4, 0.62)]
        for st, pitch, p, amp in hits:
            coin = modal_ping(0.19, [
                (3120 * pitch, 0.45, 0.07), (4680 * pitch, 0.35, 0.055),
                (6350 * pitch, 0.25, 0.042), (7920 * pitch, 0.14, 0.03),
            ])
            tick = butter_filter(rng.standard_normal(nsamp(0.015)), "high", 3500, 2) * env_ad(nsamp(0.015), 0.0005, 0.012, 3)
            mix_into(out, pan_mono(coin * amp, p), int(st * SR))
            mix_into(out, pan_mono(tick * 0.35 * amp, p), int(st * SR))
        return micro_fades(simple_reverb(out, 0.18, 0.28, 0.6), 1, 25)

    def ui_map_step(rng):
        d = 0.22
        n = nsamp(d)
        boot = freq_sweep_osc(140, 62, 0.09, "sine") * env_ad(nsamp(0.09), 0.003, 0.08, 2.5)
        slate = butter_filter(pink_noise(nsamp(0.08), rng), "band", (280, 1200), 2) * env_ad(nsamp(0.08), 0.002, 0.065, 2.4)
        quill = swept_bandpass(rng.standard_normal(nsamp(0.09)), 2800, 5600, 4.0) * env_ad(nsamp(0.09), 0.008, 0.075, 2.0)
        out = np.zeros(n)
        mix_into(out, boot * 0.8, 0)
        mix_into(out, slate * 0.55, 0)
        mix_into(out, quill * 0.32, nsamp(0.065))
        return micro_fades(out, 1.5, 16)

    def ui_achievement(rng):
        d = 1.45
        n = nsamp(d)
        out = np.zeros((n, 2))
        notes = [(0.0, 587.33, -0.35), (0.11, 739.99, -0.1), (0.22, 880.0, 0.15), (0.35, 1174.66, 0.32)]
        for st, hz, p in notes:
            bell1 = fm_tone(1.05, hz, 2.0, 1.8, 0.22, 0.55, 0.004)
            bell2 = fm_tone(0.85, hz * 2.0, 1.5, 0.6, 0.15, 0.35, 0.005) * 0.35
            mix_into(out, pan_mono(bell1 * 0.55, p), int(st * SR))
            mix_into(out, pan_mono(bell2 * 0.55, p), int(st * SR))
        # Warm octave pad bloom
        t = time_axis(d)
        pad = (np.sin(2 * math.pi * 293.66 * t) + 0.6 * np.sin(2 * math.pi * 440.0 * t) +
               0.4 * np.sin(2 * math.pi * 587.33 * t)) * env_adsr(n, 0.18, 0.3, 0.45, 0.72)
        out += ensure_stereo(butter_filter(pad * 0.18, "low", 1800, 2))
        return micro_fades(simple_reverb(out, 0.36, 0.72, 1.1), 3, 65)

    # ---------------- Cards (9) ----------------
    def card_draw(rng):
        d = 0.15
        n = nsamp(d)
        swish = swept_bandpass(pink_noise(n, rng), 1150, 4200, 2.1) * env_ad(n, 0.015, 0.12, 2.2)
        snap = butter_filter(rng.standard_normal(nsamp(0.025)), "band", (2200, 6800), 2) * env_ad(nsamp(0.025), 0.001, 0.02, 3.0)
        out = swish * 0.85
        mix_into(out, snap * 0.55, nsamp(0.042))
        return micro_fades(out, 1.5, 10)

    def card_hover(rng):
        d = 0.085
        n = nsamp(d)
        nz = swept_bandpass(pink_noise(n, rng), 2600, 5800, 2.6)
        win = np.hanning(n) ** 1.15
        return micro_fades(nz * win * 0.75, 2, 12)

    def card_play(rng):
        d = 0.22
        n = nsamp(d)
        whoosh = swept_bandpass(pink_noise(n, rng), 3400, 650, 1.9) * env_ad(n, 0.012, 0.15, 2.1)
        slap = butter_filter(rng.standard_normal(nsamp(0.045)), "band", (1400, 4800), 2) * env_ad(nsamp(0.045), 0.001, 0.032, 3.2)
        thump = freq_sweep_osc(210, 92, 0.09, "sine") * env_ad(nsamp(0.09), 0.002, 0.075, 2.4)
        out = whoosh * 0.7
        mix_into(out, slap * 0.65 + thump[:nsamp(0.045)] * 0.35, nsamp(0.068))
        mix_into(out, thump * 0.55, nsamp(0.068))
        return micro_fades(out, 1.5, 15)

    def card_shuffle(rng):
        d = 0.58
        n = nsamp(d)
        out = np.zeros((n, 2))
        times = np.linspace(0.01, 0.42, 18)
        # Slightly faster in the middle like a real riffle
        times = 0.01 + 0.42 * (0.5 - 0.5 * np.cos(np.linspace(0, math.pi, 18)))
        for i, st in enumerate(times):
            ln = nsamp(0.022)
            click = butter_filter(rng.standard_normal(ln), "band", (1800 + (i % 4) * 380, 6200), 2)
            click *= env_ad(ln, 0.001, 0.018, 3.0)
            p = math.sin(i * 0.7) * 0.38
            mix_into(out, pan_mono(click * (0.55 + 0.35 * rng.random()), p), int(st * SR))
        # Final deck square pat
        pat = freq_sweep_osc(240, 110, 0.07, "sine") * env_ad(nsamp(0.07), 0.002, 0.06, 2.6)
        pat_nz = butter_filter(pink_noise(nsamp(0.05), rng), "band", (900, 3200), 2) * env_ad(nsamp(0.05), 0.002, 0.04, 2.8)
        mix_into(out, ensure_stereo(pat * 0.5), nsamp(0.47))
        mix_into(out, ensure_stereo(pat_nz * 0.4), nsamp(0.47))
        return micro_fades(out, 2, 20)

    def card_exhaust(rng):
        d = 0.62
        n = nsamp(d)
        flare = swept_bandpass(pink_noise(n, rng), 2100, 180, 1.4) * env_adsr(n, 0.025, 0.14, 0.35, 0.32)
        crackle = np.zeros(n)
        for _ in range(42):
            pos = int(rng.uniform(0.04, 0.54) * SR)
            ln = int(rng.uniform(0.003, 0.012) * SR)
            if pos + ln < n:
                pop = butter_filter(rng.standard_normal(ln), "high", 2800, 2) * env_ad(ln, 0.0004, ln / SR * 0.9, 3)
                crackle[pos:pos + ln] += pop * rng.uniform(0.25, 0.9)
        out = pan_mono(flare * 0.85, -0.05) + np.stack([crackle, np.roll(crackle, 90)], axis=1) * 0.45
        return micro_fades(simple_reverb(out, 0.24, 0.38, 0.7), 3, 45)

    def card_upgrade(rng):
        d = 0.72
        n = nsamp(d)
        out = np.zeros((n, 2))
        steel = modal_ping(0.55, [(1174.66, 0.42, 0.24), (2349.32, 0.28, 0.19), (3520.0, 0.18, 0.14), (4980.0, 0.10, 0.09)])
        mix_into(out, ensure_stereo(steel * 0.55), 0)
        for i, (hz, p) in enumerate([(587.33, -0.35), (880.0, -0.1), (1174.66, 0.15), (1479.98, 0.35)]):
            ch = fm_tone(0.45, hz, 2.0, 0.9, 0.12, 0.28, 0.003)
            mix_into(out, pan_mono(ch * 0.38, p), int((0.05 + i * 0.075) * SR))
        return micro_fades(simple_reverb(out, 0.30, 0.48, 0.8), 2, 45)

    def card_transform(rng):
        d = 0.68
        n = nsamp(d)
        t = time_axis(d)
        nz = pink_noise(n, rng)
        sw1 = swept_bandpass(nz, 280, 3600, 3.8)
        sw2 = swept_bandpass(nz, 3400, 420, 3.5)
        env = np.sin(math.pi * (t / d)) ** 1.15
        mod = 0.5 + 0.5 * np.sin(2 * math.pi * 11.0 * t)
        prism = np.sin(2 * math.pi * (440 + 380 * np.sin(math.pi * t / d)) * t) * (0.28 * env)
        chime = modal_ping(0.32, [(987.77, 0.25, 0.18), (1479.98, 0.22, 0.14), (2217.46, 0.14, 0.11)])
        out = np.stack([sw1 * mod, sw2 * (1.0 - 0.5 * mod)], axis=1) * env[:, None] * 0.65
        out += ensure_stereo(prism)
        mix_into(out, ensure_stereo(chime * 0.6), nsamp(0.31))
        return micro_fades(simple_reverb(out, 0.32, 0.52, 0.9), 5, 45)

    def card_enchant(rng):
        d = 0.76
        n = nsamp(d)
        t = time_axis(d)
        glass = (
            0.35 * np.sin(2 * math.pi * 659.25 * t) +
            0.28 * np.sin(2 * math.pi * 987.77 * t) +
            0.20 * np.sin(2 * math.pi * 1661.22 * t)
        ) * env_adsr(n, 0.11, 0.2, 0.5, 0.38)
        scribe = swept_bandpass(rng.standard_normal(n), 2800, 6200, 5.0) * env_ad(n, 0.02, 0.28, 2.0)
        bell = fm_tone(0.5, 1318.5, 3.0, 1.1, 0.14, 0.32, 0.004)
        out = np.stack([glass * (0.85 + 0.15 * np.sin(2 * math.pi * 4.5 * t)),
                        glass * (0.85 + 0.15 * np.cos(2 * math.pi * 4.5 * t))], axis=1) * 0.62
        out += pan_mono(scribe * 0.28, -0.2)
        mix_into(out, pan_mono(bell * 0.35, 0.25), nsamp(0.20))
        return micro_fades(simple_reverb(out, 0.36, 0.62, 1.0), 4, 55)

    def card_sly(rng):
        d = 0.36
        n = nsamp(d)
        out = np.zeros((n, 2))
        swish = swept_bandpass(pink_noise(nsamp(0.14), rng), 1800, 6400, 2.8) * env_ad(nsamp(0.14), 0.005, 0.12, 2.2)
        mix_into(out, pan_mono(swish * 0.65, -0.25), 0)
        for i, (hz, st, p) in enumerate([(784.0, 0.03, -0.2), (1174.66, 0.09, 0.05), (1567.98, 0.15, 0.3)]):
            plk = freq_sweep_osc(hz * 0.94, hz * 1.04, 0.16, "tri") * env_ad(nsamp(0.16), 0.002, 0.13, 2.8)
            mix_into(out, pan_mono(plk * 0.5, p), int(st * SR))
        ping = modal_ping(0.18, [(3135.96, 0.28, 0.07), (4700.0, 0.16, 0.05)])
        mix_into(out, pan_mono(ping * 0.55, 0.32), nsamp(0.16))
        return micro_fades(simple_reverb(out, 0.18, 0.28, 0.6), 1.5, 22)

    # ---------------- Combat (15) ----------------
    def atk_slash(rng):
        d = 0.28
        n = nsamp(d)
        tear = swept_bandpass(rng.standard_normal(n), 4600, 620, 2.4) * env_ad(n, 0.006, 0.19, 2.4)
        steel = modal_ping(d, [(2880, 0.26, 0.09), (4720, 0.18, 0.07), (6100, 0.10, 0.05)])
        punch = freq_sweep_osc(220, 68, 0.09, "sine") * env_ad(nsamp(0.09), 0.002, 0.08, 2.6)
        out = tear * 0.85 + steel * 0.55
        mix_into(out, punch * 0.52, nsamp(0.025))
        return micro_fades(soft_clip(out, 1.35), 1, 18)

    def atk_heavy(rng):
        d = 0.46
        n = nsamp(d)
        wind = swept_bandpass(pink_noise(nsamp(0.14), rng), 420, 2100, 1.6) * env_ad(nsamp(0.14), 0.06, 0.08, 2.0)
        sub = freq_sweep_osc(170, 38, 0.34, "sine") * env_ad(nsamp(0.34), 0.003, 0.30, 2.2)
        crunch = butter_filter(pink_noise(nsamp(0.24), rng), "band", (220, 2600), 2) * env_ad(nsamp(0.24), 0.002, 0.20, 2.5)
        ring = modal_ping(0.36, [(740, 0.22, 0.22), (1890, 0.18, 0.16), (3150, 0.12, 0.11)])
        out = np.zeros((n, 2))
        mix_into(out, ensure_stereo(wind * 0.55), 0)
        hit = nsamp(0.075)
        impact = np.zeros(max(len(sub), len(crunch)))
        mix_into(impact, sub * 1.1, 0)
        mix_into(impact, crunch * 0.72, 0)
        mix_into(out, ensure_stereo(soft_clip(impact, 1.85)), hit)
        mix_into(out, pan_mono(ring * 0.45, 0.15), hit)
        return micro_fades(simple_reverb(out, 0.22, 0.36, 0.8), 2, 35)

    def atk_blunt(rng):
        d = 0.34
        n = nsamp(d)
        body = freq_sweep_osc(145, 44, 0.22, "tri") * env_ad(nsamp(0.22), 0.002, 0.19, 2.5)
        sub = freq_sweep_osc(120, 36, 0.24, "sine") * env_ad(nsamp(0.24), 0.002, 0.21, 2.2)
        crack = butter_filter(pink_noise(nsamp(0.14), rng), "band", (320, 1150), 2) * env_ad(nsamp(0.14), 0.001, 0.11, 3.0)
        out = np.zeros(n)
        mix_into(out, body * 0.7, 0)
        mix_into(out, sub * 0.9, 0)
        mix_into(out, crack * 0.85, 0)
        out = soft_clip(out, 1.9)
        return micro_fades(out, 1.2, 22)

    def atk_magic(rng):
        d = 0.45
        n = nsamp(d)
        out = np.zeros((n, 2))
        bolt = freq_sweep_osc(1680, 290, 0.26, "saw") * env_ad(nsamp(0.26), 0.008, 0.22, 2.0)
        bolt = butter_filter(bolt, "band", (300, 3800), 2)
        spark = swept_bandpass(rng.standard_normal(n), 3800, 1200, 3.0) * env_ad(n, 0.01, 0.32, 2.4)
        impact = fm_tone(0.32, 440, 2.7, 2.4, 0.08, 0.18, 0.003)
        sub = freq_sweep_osc(160, 52, 0.18, "sine") * env_ad(nsamp(0.18), 0.003, 0.15, 2.5)
        mix_into(out, pan_mono(bolt * 0.48, -0.15), 0)
        mix_into(out, pan_mono(spark * 0.45, 0.18), 0)
        mix_into(out, ensure_stereo(impact * 0.55 + np.pad(sub, (0, len(impact) - len(sub))) * 0.55), nsamp(0.09))
        return micro_fades(simple_reverb(out, 0.28, 0.42, 0.8), 2, 35)

    def atk_multi(rng):
        d = 0.52
        n = nsamp(d)
        out = np.zeros((n, 2))
        strikes = [(0.0, 0.9, -0.5, 0.72), (0.085, 1.05, 0.48, 0.78), (0.165, 1.2, -0.4, 0.86), (0.25, 0.88, 0.0, 1.05)]
        for st, mul, p, amp in strikes:
            ln = nsamp(0.19)
            tear = swept_bandpass(rng.standard_normal(ln), 4200 * mul, 680 * mul, 2.4) * env_ad(ln, 0.004, 0.14, 2.6)
            ring = modal_ping(0.16, [(2600 * mul, 0.22, 0.06), (4300 * mul, 0.12, 0.045)])
            punch = freq_sweep_osc(210 * mul, 68, 0.075, "sine") * env_ad(nsamp(0.075), 0.001, 0.065, 2.8)
            mix_into(out, pan_mono((tear * 0.75 + np.pad(ring, (0, ln - len(ring))) * 0.45) * amp, p), int(st * SR))
            mix_into(out, pan_mono(punch * 0.5 * amp, p), int(st * SR))
        return micro_fades(soft_clip(out, 1.35), 1, 22)

    def hit_player(rng):
        d = 0.32
        n = nsamp(d)
        sub = freq_sweep_osc(132, 42, 0.24, "sine") * env_ad(nsamp(0.24), 0.002, 0.20, 2.1)
        grit = butter_filter(pink_noise(nsamp(0.18), rng), "band", (180, 1300), 2) * env_ad(nsamp(0.18), 0.002, 0.15, 2.6)
        sting = fm_tone(0.24, 155, 1.414, 2.2, 0.08, 0.16, 0.003)
        out = np.zeros(n)
        mix_into(out, sub * 0.95, 0)
        mix_into(out, grit * 0.75, 0)
        mix_into(out, butter_filter(sting * 0.35, "low", 900, 2), 0)
        return micro_fades(soft_clip(out, 1.7), 1, 24)

    def hit_enemy(rng):
        d = 0.22
        n = nsamp(d)
        snap = butter_filter(rng.standard_normal(nsamp(0.06)), "band", (900, 3200), 2) * env_ad(nsamp(0.06), 0.001, 0.048, 3.0)
        punch = freq_sweep_osc(200, 62, 0.14, "sine") * env_ad(nsamp(0.14), 0.002, 0.11, 2.5)
        out = np.zeros(n)
        mix_into(out, snap * 0.85, 0)
        mix_into(out, punch * 0.88, 0)
        return micro_fades(soft_clip(out, 1.5), 1, 16)

    def block_gain(rng):
        d = 0.30
        n = nsamp(d)
        clang = modal_ping(d, [(520, 0.42, 0.15), (1180, 0.34, 0.12), (1860, 0.24, 0.09), (2940, 0.12, 0.06)])
        thud = freq_sweep_osc(175, 85, 0.12, "sine") * env_ad(nsamp(0.12), 0.002, 0.10, 2.4)
        out = pan_mono(clang * 0.72, 0.08) + ensure_stereo(np.pad(thud, (0, n - len(thud))) * 0.52)
        return micro_fades(simple_reverb(out, 0.18, 0.28, 0.6), 1.5, 22)

    def block_break(rng):
        d = 0.54
        n = nsamp(d)
        out = np.zeros((n, 2))
        crack = butter_filter(rng.standard_normal(nsamp(0.09)), "high", 1400, 2) * env_ad(nsamp(0.09), 0.001, 0.075, 2.5)
        drop = freq_sweep_osc(420, 75, 0.26, "saw") * env_ad(nsamp(0.26), 0.002, 0.22, 2.2)
        drop = butter_filter(drop, "low", 1100, 3)
        mix_into(out, ensure_stereo(crack * 0.85), 0)
        mix_into(out, ensure_stereo(drop * 0.42), 0)
        for i in range(14):
            st = rng.uniform(0.02, 0.32)
            f = rng.uniform(1800, 6800)
            shard = modal_ping(0.18, [(f, 0.35, rng.uniform(0.03, 0.09)), (f * 1.41, 0.2, 0.04)])
            mix_into(out, pan_mono(shard * rng.uniform(0.25, 0.55), rng.uniform(-0.7, 0.7)), int(st * SR))
        return micro_fades(simple_reverb(out, 0.24, 0.38, 0.7), 1.5, 38)

    def buff_apply(rng):
        d = 0.42
        n = nsamp(d)
        out = np.zeros((n, 2))
        for i, (hz, st, p) in enumerate([(293.66, 0.0, -0.2), (440.0, 0.065, 0.0), (587.33, 0.13, 0.22)]):
            sig = fm_tone(0.29, hz, 2.0, 1.0, 0.09, 0.19, 0.01)
            mix_into(out, pan_mono(sig * 0.46, p), int(st * SR))
        spark = swept_bandpass(rng.standard_normal(n), 2200, 5800, 3.0) * env_ad(n, 0.08, 0.28, 2.2)
        out += ensure_stereo(spark * 0.16)
        return micro_fades(simple_reverb(out, 0.26, 0.40, 0.75), 3, 35)

    def debuff_apply(rng):
        d = 0.46
        n = nsamp(d)
        t = time_axis(d)
        vib = 1.0 + 0.025 * np.sin(2 * math.pi * 14.0 * t)
        f = (349.23 * ((246.94 / 349.23) ** (t / d))) * vib
        phase = 2 * math.pi * np.cumsum(f) / SR
        groan = np.sin(phase + 1.4 * np.sin(phase * 1.414) * np.exp(-t / 0.24)) * env_adsr(n, 0.03, 0.1, 0.55, 0.24)
        hiss = swept_bandpass(pink_noise(n, rng), 1800, 420, 2.4) * env_ad(n, 0.02, 0.36, 1.8)
        out = pan_mono(butter_filter(groan * 0.58, "low", 1400, 2), -0.1) + pan_mono(hiss * 0.38, 0.12)
        return micro_fades(simple_reverb(out, 0.26, 0.42, 0.8), 3, 40)

    def heal(rng):
        d = 0.68
        n = nsamp(d)
        out = np.zeros((n, 2))
        notes = [(0.0, 523.25, -0.35), (0.07, 659.25, -0.18), (0.14, 783.99, 0.0), (0.21, 987.77, 0.18), (0.29, 1174.66, 0.35)]
        for st, hz, p in notes:
            ch = fm_tone(0.39, hz, 1.0, 0.45, 0.12, 0.26, 0.012)
            mix_into(out, pan_mono(ch * 0.36, p), int(st * SR))
        t = time_axis(d)
        pad = (np.sin(2 * math.pi * 261.63 * t) + 0.5 * np.sin(2 * math.pi * 392.0 * t)) * env_adsr(n, 0.12, 0.18, 0.35, 0.32)
        out += ensure_stereo(pad * 0.16)
        return micro_fades(simple_reverb(out, 0.34, 0.58, 0.9), 5, 50)

    def death_enemy(rng):
        d = 0.78
        n = nsamp(d)
        thud = freq_sweep_osc(130, 38, 0.28, "sine") * env_ad(nsamp(0.28), 0.004, 0.24, 2.0)
        wail = freq_sweep_osc(480, 64, 0.68, "saw") * env_adsr(nsamp(0.68), 0.02, 0.2, 0.35, 0.35)
        wail = butter_filter(wail, "band", (110, 950), 2)
        smoke = swept_bandpass(pink_noise(n, rng), 2400, 260, 1.5) * env_ad(n, 0.03, 0.62, 1.9)
        out = np.zeros((n, 2))
        mix_into(out, ensure_stereo(soft_clip(thud * 0.85, 1.5)), 0)
        mix_into(out, pan_mono(wail * 0.35, -0.15), nsamp(0.05))
        mix_into(out, pan_mono(smoke * 0.65, 0.1), nsamp(0.04))
        return micro_fades(simple_reverb(out, 0.32, 0.55, 0.95), 2, 55)

    def turn_start(rng):
        d = 0.52
        n = nsamp(d)
        bell = fm_tone(d, 293.66, 2.0, 1.3, 0.14, 0.26, 0.004) + 0.45 * fm_tone(d, 440.0, 1.5, 0.6, 0.1, 0.2, 0.005)
        breeze = swept_bandpass(pink_noise(nsamp(0.28), rng), 600, 2800, 2.0) * env_ad(nsamp(0.28), 0.05, 0.2, 1.8)
        out = pan_mono(bell * 0.58, 0.0)
        mix_into(out, pan_mono(breeze * 0.28, -0.12), 0)
        return micro_fades(simple_reverb(out, 0.28, 0.48, 0.85), 3, 45)

    def turn_end(rng):
        d = 0.42
        n = nsamp(d)
        sand = butter_filter(rng.standard_normal(nsamp(0.18)), "band", (2600, 7400), 2) * env_ad(nsamp(0.18), 0.02, 0.14, 1.6)
        n1 = modal_ping(0.25, [(220.0, 0.42, 0.14), (440.0, 0.18, 0.10)])
        n2 = modal_ping(0.26, [(164.81, 0.46, 0.18), (329.63, 0.18, 0.12)])
        out = np.zeros((n, 2))
        mix_into(out, pan_mono(sand * 0.28, -0.18), 0)
        mix_into(out, pan_mono(n1 * 0.58, -0.06), nsamp(0.02))
        mix_into(out, pan_mono(n2 * 0.62, 0.08), nsamp(0.13))
        return micro_fades(simple_reverb(out, 0.24, 0.36, 0.7), 2, 36)

    # ---------------- Class-Specific (16) ----------------
    def ironclad_rage(rng):
        d = 0.64
        n = nsamp(d)
        t = time_axis(d)
        roar = (np.sin(2 * math.pi * 73.42 * t) + 0.75 * np.sin(2 * math.pi * 110.0 * t) +
                0.4 * np.sin(2 * math.pi * 146.83 * t))
        roar = soft_clip(roar * (1.2 + 0.4 * np.sin(2 * math.pi * 18.0 * t)), 2.6) * env_adsr(n, 0.04, 0.14, 0.6, 0.28)
        fire = swept_bandpass(pink_noise(n, rng), 320, 2200, 1.3) * env_adsr(n, 0.03, 0.15, 0.5, 0.30)
        anvil = modal_ping(0.45, [(680, 0.3, 0.2), (1490, 0.22, 0.16), (2880, 0.15, 0.11)])
        out = ensure_stereo(butter_filter(roar * 0.48, "low", 1100, 2)) + pan_mono(fire * 0.58, -0.1)
        mix_into(out, pan_mono(anvil * 0.48, 0.18), nsamp(0.02))
        return micro_fades(simple_reverb(out, 0.24, 0.44, 0.85), 3, 45)

    def silent_shiv(rng):
        d = 0.19
        n = nsamp(d)
        zip_s = swept_bandpass(rng.standard_normal(n), 6800, 1750, 3.6) * env_ad(n, 0.003, 0.12, 2.8)
        needle = modal_ping(0.16, [(4180, 0.28, 0.055), (6280, 0.18, 0.04)])
        out = zip_s * 0.85
        mix_into(out, needle * 0.55, nsamp(0.02))
        return micro_fades(out, 1, 12)

    def silent_poison(rng):
        d = 0.54
        n = nsamp(d)
        sizzle = swept_bandpass(rng.standard_normal(n), 5200, 2100, 1.8) * env_adsr(n, 0.02, 0.14, 0.5, 0.26)
        out = pan_mono(sizzle * 0.52, 0.0)
        for i in range(9):
            st = rng.uniform(0.01, 0.38)
            bl = rng.uniform(0.045, 0.085)
            f0 = rng.uniform(340, 780)
            bub = freq_sweep_osc(f0, f0 * rng.uniform(1.8, 2.8), bl, "sine")
            bub *= env_ad(len(bub), 0.004, bl * 0.85, 2.2)
            mix_into(out, pan_mono(bub * rng.uniform(0.28, 0.55), rng.uniform(-0.4, 0.4)), int(st * SR))
        return micro_fades(simple_reverb(out, 0.18, 0.30, 0.6), 3, 35)

    def necro_osty(rng):
        d = 0.48
        n = nsamp(d)
        out = np.zeros((n, 2))
        clacks = [(0.0, 1180, -0.3), (0.062, 1620, 0.22), (0.118, 940, -0.15), (0.18, 1980, 0.32), (0.25, 1340, 0.0)]
        for st, f, p in clacks:
            bone = modal_ping(0.11, [(f, 0.48, 0.025), (f * 1.63, 0.32, 0.018), (f * 2.41, 0.18, 0.012)])
            mix_into(out, pan_mono(bone * 0.62, p), int(st * SR))
        draft = swept_bandpass(pink_noise(n, rng), 420, 1350, 3.2) * env_adsr(n, 0.05, 0.15, 0.4, 0.2)
        out += pan_mono(draft * 0.42, 0.0)
        return micro_fades(simple_reverb(out, 0.28, 0.42, 0.85), 2, 35)

    def necro_doom(rng):
        d = 0.86
        n = nsamp(d)
        t = time_axis(d)
        # Iron graveyard bell with eerie tritone partial
        bell = modal_ping(d, [
            (110.0, 0.62, 0.62), (155.56, 0.32, 0.48), (220.0, 0.28, 0.42),
            (311.13, 0.20, 0.34), (493.88, 0.12, 0.22), (830.0, 0.07, 0.14),
        ])
        sub = np.sin(2 * math.pi * (55.0 + 4.0 * np.exp(-t / 0.15)) * t) * env_ad(n, 0.008, 0.8, 1.8)
        chill = swept_bandpass(pink_noise(n, rng), 1600, 320, 2.2) * env_ad(n, 0.04, 0.72, 1.8)
        out = ensure_stereo(bell * 0.72 + sub * 0.42) + np.stack([chill * 0.3, np.roll(chill, 140) * 0.3], axis=1)
        return micro_fades(simple_reverb(out, 0.40, 0.82, 1.25), 2, 65)

    def regent_star(rng):
        d = 0.62
        n = nsamp(d)
        out = np.zeros((n, 2))
        chord = [(739.99, 0.0, -0.35), (1108.73, 0.04, -0.1), (1661.22, 0.08, 0.15), (2489.02, 0.12, 0.35)]
        for hz, st, p in chord:
            sig = fm_tone(0.50, hz, 2.0, 0.7, 0.14, 0.30, 0.008)
            mix_into(out, pan_mono(sig * 0.38, p), int(st * SR))
        dust = butter_filter(rng.standard_normal(n), "high", 5200, 2) * env_ad(n, 0.05, 0.45, 2.2)
        out += np.stack([dust * 0.08, np.roll(dust, 120) * 0.08], axis=1)
        return micro_fades(simple_reverb(out, 0.38, 0.64, 1.05), 3, 55)

    def regent_forge(rng):
        d = 0.66
        n = nsamp(d)
        anvil = modal_ping(0.62, [
            (640.0, 0.48, 0.32), (1292.0, 0.38, 0.25), (2180.0, 0.26, 0.19),
            (3110.0, 0.18, 0.14), (4260.0, 0.10, 0.10),
        ])
        thud = freq_sweep_osc(165, 58, 0.16, "sine") * env_ad(nsamp(0.16), 0.002, 0.13, 2.6)
        steam = swept_bandpass(rng.standard_normal(nsamp(0.38)), 5800, 1900, 1.5) * env_ad(nsamp(0.38), 0.02, 0.32, 2.0)
        out = ensure_stereo(anvil * 0.72)
        mix_into(out, ensure_stereo(thud * 0.68), 0)
        mix_into(out, pan_mono(steam * 0.35, 0.22), nsamp(0.06))
        return micro_fades(simple_reverb(out, 0.28, 0.46, 0.85), 1.5, 45)

    def defect_channel(rng):
        d = 0.42
        n = nsamp(d)
        sweep = freq_sweep_osc(220, 1320, 0.24, "tri") * env_adsr(nsamp(0.24), 0.02, 0.05, 0.7, 0.08)
        relay = modal_ping(0.06, [(2400, 0.38, 0.015), (900, 0.28, 0.018)])
        hum = fm_tone(0.24, 330, 2.0, 0.8, 0.12, 0.18, 0.01)
        out = np.zeros((n, 2))
        mix_into(out, pan_mono(sweep * 0.55, -0.15), 0)
        mix_into(out, ensure_stereo(relay * 0.65), nsamp(0.19))
        mix_into(out, pan_mono(hum * 0.48, 0.15), nsamp(0.18))
        return micro_fades(simple_reverb(out, 0.20, 0.32, 0.65), 2, 28)

    def defect_evoke(rng):
        d = 0.48
        n = nsamp(d)
        suction = freq_sweep_osc(240, 880, 0.11, "sine") * env_ad(nsamp(0.11), 0.08, 0.03, 1.5)
        pop = freq_sweep_osc(1180, 120, 0.26, "saw") * env_ad(nsamp(0.26), 0.002, 0.22, 2.4)
        pop = butter_filter(pop, "low", 2800, 2)
        burst = swept_bandpass(rng.standard_normal(nsamp(0.30)), 5400, 900, 2.0) * env_ad(nsamp(0.30), 0.002, 0.25, 2.4)
        out = np.zeros((n, 2))
        mix_into(out, ensure_stereo(suction * 0.42), 0)
        mix_into(out, pan_mono(pop * 0.58, -0.08), nsamp(0.095))
        mix_into(out, pan_mono(burst * 0.52, 0.1), nsamp(0.095))
        return micro_fades(simple_reverb(out, 0.26, 0.38, 0.75), 2, 35)

    def defect_lightning(rng):
        d = 0.39
        n = nsamp(d)
        t = time_axis(d)
        jitter = 1.0 + 0.65 * np.sign(np.sin(2 * math.pi * 47.0 * t + rng.uniform(0, 6))) * rng.uniform(0.3, 1.0, n)
        arc = np.sin(2 * math.pi * np.cumsum(380.0 * jitter) / SR)
        arc = soft_clip(arc * 1.8, 2.5) * env_ad(n, 0.002, 0.28, 2.6)
        snap = butter_filter(rng.standard_normal(n), "band", (2200, 9000), 2) * env_ad(n, 0.001, 0.22, 3.0)
        thunder = freq_sweep_osc(150, 48, 0.25, "sine") * env_ad(nsamp(0.25), 0.003, 0.22, 2.2)
        out = pan_mono(arc * 0.38, -0.2) + pan_mono(snap * 0.65, 0.2)
        mix_into(out, ensure_stereo(thunder * 0.62), 0)
        return micro_fades(simple_reverb(out, 0.22, 0.32, 0.7), 1, 25)

    def defect_frost(rng):
        d = 0.48
        n = nsamp(d)
        out = np.zeros((n, 2))
        partials = [(2489, 0.0, -0.4), (3136, 0.035, 0.3), (3951, 0.075, -0.2), (4978, 0.11, 0.35), (6272, 0.15, 0.0)]
        for f, st, p in partials:
            ic = modal_ping(0.32, [(f, 0.38, 0.15), (f * 1.5, 0.18, 0.09)])
            mix_into(out, pan_mono(ic * 0.55, p), int(st * SR))
        frost = butter_filter(rng.standard_normal(n), "high", 4800, 2) * env_ad(n, 0.015, 0.36, 2.2)
        out += np.stack([frost * 0.18, np.roll(frost, 80) * 0.18], axis=1)
        return micro_fades(simple_reverb(out, 0.32, 0.52, 0.9), 2, 42)

    def defect_dark(rng):
        d = 0.62
        n = nsamp(d)
        t = time_axis(d)
        pulse = (np.sin(2 * math.pi * 55.0 * t) + 0.9 * np.sin(2 * math.pi * 58.5 * t) +
                 0.45 * np.sin(2 * math.pi * 110.0 * t)) * env_adsr(n, 0.05, 0.15, 0.6, 0.26)
        pulse = butter_filter(soft_clip(pulse * 0.8, 1.5), "low", 460, 3)
        vac = swept_bandpass(pink_noise(n, rng), 1800, 140, 2.6) * env_adsr(n, 0.08, 0.14, 0.4, 0.26)
        ring = modal_ping(0.55, [(329.63, 0.16, 0.35), (466.16, 0.12, 0.28)])
        out = ensure_stereo(pulse * 0.72) + pan_mono(vac * 0.5, -0.15)
        mix_into(out, pan_mono(ring * 0.35, 0.2), 0)
        return micro_fades(simple_reverb(out, 0.30, 0.56, 1.0), 4, 48)

    def defect_plasma(rng):
        d = 0.58
        n = nsamp(d)
        t = time_axis(d)
        chorus = (
            fm_tone(d, 440.0, 2.0, 0.8, 0.22, 0.36, 0.02) +
            0.75 * fm_tone(d, 659.25, 1.5, 0.6, 0.18, 0.32, 0.025) +
            0.55 * fm_tone(d, 880.0, 2.0, 0.5, 0.15, 0.28, 0.03)
        )
        shimmer = swept_bandpass(rng.standard_normal(n), 2800, 7200, 2.5) * env_adsr(n, 0.04, 0.14, 0.45, 0.26)
        hum = np.sin(2 * math.pi * 110.0 * t + 0.6 * np.sin(2 * math.pi * 220.0 * t)) * env_adsr(n, 0.03, 0.1, 0.5, 0.25)
        out = np.stack([chorus * 0.42, np.roll(chorus, 65) * 0.42], axis=1) + ensure_stereo(hum * 0.26) + pan_mono(shimmer * 0.22, 0.18)
        return micro_fades(simple_reverb(out, 0.30, 0.50, 0.9), 3, 45)

    def fool_shoot(rng):
        d = 0.23
        n = nsamp(d)
        cock = modal_ping(0.035, [(2800, 0.45, 0.008), (1120, 0.35, 0.01)])
        pop = freq_sweep_osc(260, 65, 0.085, "sine") * env_ad(nsamp(0.085), 0.001, 0.075, 2.8)
        dart = swept_bandpass(rng.standard_normal(nsamp(0.16)), 5800, 1450, 3.8) * env_ad(nsamp(0.16), 0.004, 0.14, 2.5)
        out = np.zeros(n)
        mix_into(out, cock * 0.72, 0)
        mix_into(out, pop * 0.85, nsamp(0.018))
        mix_into(out, dart * 0.72, nsamp(0.025))
        return micro_fades(soft_clip(out, 1.4), 1, 14)

    def fool_impale(rng):
        d = 0.31
        n = nsamp(d)
        spike = modal_ping(0.16, [(3400, 0.38, 0.035), (1850, 0.32, 0.045)])
        thunk = freq_sweep_osc(195, 72, 0.12, "tri") * env_ad(nsamp(0.12), 0.002, 0.10, 2.6)
        twang = freq_sweep_osc(420, 390, 0.24, "saw") * env_ad(nsamp(0.24), 0.003, 0.19, 2.8)
        twang = butter_filter(twang, "band", (260, 1600), 3)
        out = np.zeros(n)
        mix_into(out, spike * 0.75, 0)
        mix_into(out, thunk * 0.85, nsamp(0.01))
        mix_into(out, twang * 0.38, nsamp(0.018))
        return micro_fades(soft_clip(out, 1.45), 1, 18)

    def fool_dislodge(rng):
        d = 0.34
        n = nsamp(d)
        pop = freq_sweep_osc(240, 920, 0.09, "sine") * env_ad(nsamp(0.09), 0.003, 0.08, 2.2)
        t = time_axis(0.26)
        spring = np.sin(2 * math.pi * (380 + 180 * np.exp(-t / 0.06) * np.sin(2 * math.pi * 24 * t)) * t) * env_ad(len(t), 0.002, 0.22, 2.3)
        whip = swept_bandpass(rng.standard_normal(nsamp(0.14)), 1600, 5200, 2.6) * env_ad(nsamp(0.14), 0.004, 0.12, 2.4)
        out = np.zeros((n, 2))
        mix_into(out, pan_mono(pop * 0.72, -0.15), 0)
        mix_into(out, pan_mono(spring * 0.48, 0.18), nsamp(0.055))
        mix_into(out, pan_mono(whip * 0.45, 0.0), nsamp(0.04))
        return micro_fades(simple_reverb(out, 0.18, 0.28, 0.6), 1.5, 22)

    # ---------------- Rooms / Items (7) ----------------
    def potion_use(rng):
        d = 0.58
        n = nsamp(d)
        out = np.zeros((n, 2))
        cork = freq_sweep_osc(320, 980, 0.065, "sine") * env_ad(nsamp(0.065), 0.002, 0.055, 2.4)
        mix_into(out, pan_mono(cork * 0.78, -0.1), 0)
        for st, f0 in [(0.11, 360), (0.21, 460), (0.31, 560)]:
            glug = freq_sweep_osc(f0, f0 * 2.1, 0.075, "sine") * env_ad(nsamp(0.075), 0.006, 0.065, 2.0)
            mix_into(out, pan_mono(glug * 0.55, rng.uniform(-0.2, 0.2)), int(st * SR))
        fizz = butter_filter(rng.standard_normal(nsamp(0.32)), "high", 4200, 2) * env_ad(nsamp(0.32), 0.02, 0.28, 2.0)
        mix_into(out, pan_mono(fizz * 0.22, 0.15), nsamp(0.20))
        return micro_fades(simple_reverb(out, 0.20, 0.30, 0.65), 1.5, 32)

    def relic_obtain(rng):
        d = 0.92
        n = nsamp(d)
        out = np.zeros((n, 2))
        notes = [(0.0, 659.25, -0.3), (0.10, 987.77, -0.05), (0.21, 1318.51, 0.18), (0.33, 1661.22, 0.35)]
        for st, hz, p in notes:
            bell = fm_tone(0.62, hz, 2.0, 1.2, 0.16, 0.36, 0.005)
            mix_into(out, pan_mono(bell * 0.44, p), int(st * SR))
        slide = swept_bandpass(pink_noise(nsamp(0.35), rng), 900, 3200, 2.4) * env_ad(nsamp(0.35), 0.04, 0.28, 2.0)
        mix_into(out, ensure_stereo(slide * 0.18), 0)
        return micro_fades(simple_reverb(out, 0.36, 0.66, 1.05), 3, 55)

    def ancient_blessing(rng):
        d = 1.48
        n = nsamp(d)
        t = time_axis(d)
        monolith = (np.sin(2 * math.pi * 87.31 * t) + 0.65 * np.sin(2 * math.pi * 130.81 * t)) * env_adsr(n, 0.18, 0.25, 0.55, 0.68)
        bowls = (
            0.35 * np.sin(2 * math.pi * 349.23 * t) +
            0.28 * np.sin(2 * math.pi * 523.25 * t) +
            0.22 * np.sin(2 * math.pi * 783.99 * t) +
            0.16 * np.sin(2 * math.pi * 1046.5 * t)
        ) * env_adsr(n, 0.28, 0.3, 0.48, 0.72)
        shimmer = swept_bandpass(pink_noise(n, rng), 1800, 5200, 3.0) * env_adsr(n, 0.3, 0.3, 0.25, 0.6)
        out = ensure_stereo(butter_filter(monolith * 0.42, "low", 480, 2))
        out += np.stack([bowls * (0.9 + 0.1 * np.sin(2 * math.pi * 2.2 * t)),
                         bowls * (0.9 + 0.1 * np.cos(2 * math.pi * 2.2 * t))], axis=1) * 0.55
        out += pan_mono(shimmer * 0.16, 0.0)
        return micro_fades(simple_reverb(out, 0.44, 0.85, 1.3), 8, 90)

    def campfire_rest(rng):
        d = 1.25
        n = nsamp(d)
        t = time_axis(d)
        hearth = butter_filter(pink_noise(n, rng), "band", (140, 880), 2) * env_adsr(n, 0.16, 0.24, 0.45, 0.55)
        crackle = np.zeros(n)
        for _ in range(38):
            pos = int(rng.uniform(0.05, 1.15) * SR)
            ln = int(rng.uniform(0.002, 0.011) * SR)
            if pos + ln < n:
                pop = butter_filter(rng.standard_normal(ln), "high", 2400, 2) * env_ad(ln, 0.0004, ln / SR * 0.9, 3)
                crackle[pos:pos + ln] += pop * rng.uniform(0.25, 0.95)
        pad = (np.sin(2 * math.pi * 261.63 * t) + 0.5 * np.sin(2 * math.pi * 329.63 * t) +
               0.4 * np.sin(2 * math.pi * 370.0 * t)) * env_adsr(n, 0.22, 0.28, 0.35, 0.55)
        out = ensure_stereo(hearth * 0.38) + np.stack([crackle, np.roll(crackle, 70)], axis=1) * 0.38 + ensure_stereo(butter_filter(pad * 0.24, "low", 1400, 2))
        return micro_fades(simple_reverb(out, 0.28, 0.52, 0.85), 8, 80)

    def campfire_smith(rng):
        d = 0.98
        n = nsamp(d)
        out = np.zeros((n, 2))
        for st, mul, amp in [(0.0, 1.0, 1.0), (0.34, 1.04, 0.92)]:
            anvil = modal_ping(0.56, [
                (700 * mul, 0.45, 0.28), (1415 * mul, 0.34, 0.22), (2420 * mul, 0.24, 0.16), (3780 * mul, 0.14, 0.11)
            ])
            thud = freq_sweep_osc(155, 55, 0.14, "sine") * env_ad(nsamp(0.14), 0.002, 0.12, 2.5)
            mix_into(out, ensure_stereo(anvil * 0.68 * amp), int(st * SR))
            mix_into(out, ensure_stereo(thud * 0.58 * amp), int(st * SR))
        steam = swept_bandpass(rng.standard_normal(nsamp(0.32)), 5200, 1600, 1.5) * env_ad(nsamp(0.32), 0.02, 0.27, 2.0)
        mix_into(out, pan_mono(steam * 0.28, 0.2), nsamp(0.54))
        return micro_fades(simple_reverb(out, 0.26, 0.45, 0.85), 1.5, 45)

    def chest_open(rng):
        d = 0.92
        n = nsamp(d)
        out = np.zeros((n, 2))
        latch = modal_ping(0.08, [(1680, 0.45, 0.018), (620, 0.35, 0.022), (3100, 0.22, 0.012)])
        mix_into(out, pan_mono(latch * 0.72, -0.1), 0)
        # Aged oak creak
        ct = time_axis(0.34)
        creak_f = 190 + 95 * np.sin(2 * math.pi * 2.5 * ct) + 35 * np.sin(2 * math.pi * 17 * ct)
        creak = np.sin(2 * math.pi * np.cumsum(creak_f) / SR)
        creak = swept_bandpass(soft_clip(creak * 1.4, 2.0), 420, 1450, 4.0) * env_adsr(len(ct), 0.04, 0.1, 0.5, 0.12)
        mix_into(out, pan_mono(creak * 0.46, -0.22), nsamp(0.08))
        # Shimmer reveal
        for i, (hz, p) in enumerate([(659.25, -0.25), (829.6, -0.05), (987.77, 0.15), (1318.5, 0.32)]):
            ch = fm_tone(0.52, hz, 2.0, 0.65, 0.15, 0.32, 0.008)
            mix_into(out, pan_mono(ch * 0.34, p), int((0.30 + i * 0.065) * SR))
        return micro_fades(simple_reverb(out, 0.32, 0.56, 0.95), 2, 55)

    def shop_buy(rng):
        d = 0.54
        n = nsamp(d)
        out = np.zeros((n, 2))
        for st, pitch, p in [(0.0, 0.96, -0.25), (0.055, 1.08, 0.18), (0.11, 1.0, -0.05)]:
            coin = modal_ping(0.18, [(3200 * pitch, 0.4, 0.06), (4850 * pitch, 0.3, 0.045), (6400 * pitch, 0.2, 0.035)])
            mix_into(out, pan_mono(coin * 0.65, p), int(st * SR))
        ding = modal_ping(0.38, [(783.99, 0.36, 0.20), (1567.98, 0.22, 0.15)])
        ding2 = modal_ping(0.36, [(1174.66, 0.38, 0.22), (2349.32, 0.20, 0.15)])
        mix_into(out, pan_mono(ding * 0.52, -0.1), nsamp(0.16))
        mix_into(out, pan_mono(ding2 * 0.55, 0.15), nsamp(0.24))
        return micro_fades(simple_reverb(out, 0.22, 0.36, 0.7), 1.5, 32)

    local = locals()
    for name in [
        "ui_click", "ui_hover", "ui_open", "ui_close", "ui_error", "ui_gold", "ui_map_step", "ui_achievement",
        "card_draw", "card_hover", "card_play", "card_shuffle", "card_exhaust", "card_upgrade", "card_transform", "card_enchant", "card_sly",
        "atk_slash", "atk_heavy", "atk_blunt", "atk_magic", "atk_multi", "hit_player", "hit_enemy", "block_gain", "block_break", "buff_apply", "debuff_apply", "heal", "death_enemy", "turn_start", "turn_end",
        "ironclad_rage", "silent_shiv", "silent_poison", "necro_osty", "necro_doom", "regent_star", "regent_forge",
        "defect_channel", "defect_evoke", "defect_lightning", "defect_frost", "defect_dark", "defect_plasma",
        "fool_shoot", "fool_impale", "fool_dislodge",
        "potion_use", "relic_obtain", "ancient_blessing", "campfire_rest", "campfire_smith", "chest_open", "shop_buy",
    ]:
        g[name] = local[name]
    return g


# ---------------------------------------------------------------------------
# 18 Atmospheric Dark-Fantasy Fallback BGM Loops / Stingers
# ---------------------------------------------------------------------------

def parse_scale(key_name: str) -> Tuple[int, List[int]]:
    """Return (root_midi_octave_2, semitone_intervals)."""
    k = key_name.lower()
    note_map = {
        "c": 36, "c#": 37, "db": 37, "d": 38, "d#": 39, "eb": 39,
        "e": 40, "f": 41, "f#": 42, "gb": 42, "g": 43, "g#": 44, "ab": 44,
        "a": 45, "a#": 46, "bb": 46, "b": 47,
    }
    root_tok = k.split()[0]
    root = note_map.get(root_tok, 38)
    if "phrygian dominant" in k:
        iv = [0, 1, 4, 5, 7, 8, 10]
    elif "phrygian" in k:
        iv = [0, 1, 3, 5, 7, 8, 10]
    elif "locrian" in k:
        iv = [0, 1, 3, 5, 6, 8, 10]
    elif "harmonic" in k:
        iv = [0, 2, 3, 5, 7, 8, 11]
    elif "dorian" in k:
        iv = [0, 2, 3, 5, 7, 9, 10]
    elif "lydian" in k:
        iv = [0, 2, 4, 6, 7, 9, 11]
    elif "major" in k:
        iv = [0, 2, 4, 5, 7, 9, 11]
    else:  # natural minor
        iv = [0, 2, 3, 5, 7, 8, 10]
    return root, iv


def scale_midi(root: int, iv: List[int], degree: int, octave_offset: int = 0) -> int:
    octs, idx = divmod(degree, len(iv))
    return root + iv[idx] + 12 * (octs + octave_offset)


def synth_pad_chord(dur_s: float, midis: List[int], brightness: float = 900.0,
                    detune_cents: float = 7.0, attack: float = 0.6, release: float = 0.8) -> np.ndarray:
    n = int(round(dur_s * SR))
    t = np.arange(n, dtype=np.float64) / SR
    l_sig = np.zeros(n)
    r_sig = np.zeros(n)
    det = 2.0 ** (detune_cents / 1200.0)
    for m in midis:
        hz = midi_to_hz(m)
        # Warm bowed/organ harmonic stack
        for amp, mul in [(1.0, 1.0), (0.42, 2.0), (0.18, 3.0), (0.08, 4.0)]:
            l_sig += amp * np.sin(2 * math.pi * hz * mul * t + 0.1 * mul)
            r_sig += amp * np.sin(2 * math.pi * hz * det * mul * t + 0.7 * mul)
        l_sig += 0.28 * np.sin(2 * math.pi * (hz / det) * t)
        r_sig += 0.28 * np.sin(2 * math.pi * hz * t)
    l_sig /= max(len(midis), 1)
    r_sig /= max(len(midis), 1)
    st = np.stack([l_sig, r_sig], axis=1)
    st = butter_filter(st, "low", brightness, 2)
    env = env_adsr(n, attack, 0.25, 0.78, release)
    return st * env[:, None]


def synth_plucked_note(hz: float, dur_s: float, brightness: float = 2200.0, decay_tau: float = 0.55) -> np.ndarray:
    t = time_axis(dur_s)
    # Warm harp / lute / celesta hybrid
    y = (0.65 * np.sin(2 * math.pi * hz * t) +
         0.32 * np.sin(2 * math.pi * 2 * hz * t) * np.exp(-t / (decay_tau * 0.6)) +
         0.16 * np.sin(2 * math.pi * 3 * hz * t) * np.exp(-t / (decay_tau * 0.35)))
    env = (1.0 - np.exp(-t / 0.004)) * np.exp(-t / decay_tau)
    return butter_filter(y * env, "low", min(brightness, SR * 0.44), 2)


def synth_bell_note(hz: float, dur_s: float, mod_idx: float = 1.6, tau: float = 1.1) -> np.ndarray:
    return fm_tone(dur_s, hz, 2.0, mod_idx, tau * 0.32, tau, 0.005)


def synth_drum_hit(kind: str, rng: np.random.Generator) -> np.ndarray:
    if kind == "taiko":
        d = 0.36
        body = freq_sweep_osc(118, 42, d, "sine") * env_ad(int(d * SR), 0.004, 0.32, 2.2)
        skin = butter_filter(pink_noise(nsamp(0.16), rng), "band", (140, 620), 2) * env_ad(nsamp(0.16), 0.002, 0.12, 3.0)
        return soft_clip(body * 0.9 + np.pad(skin, (0, len(body) - len(skin))) * 0.42, 1.5)
    if kind == "frame":
        d = 0.22
        body = freq_sweep_osc(165, 76, d, "sine") * env_ad(int(d * SR), 0.003, 0.19, 2.5)
        nz = butter_filter(pink_noise(nsamp(0.10), rng), "band", (320, 1400), 2) * env_ad(nsamp(0.10), 0.002, 0.08, 3.0)
        return body * 0.72 + np.pad(nz, (0, len(body) - len(nz))) * 0.35
    if kind == "anvil":
        return modal_ping(0.42, [(720, 0.35, 0.2), (1480, 0.28, 0.15), (2690, 0.18, 0.1)]) * 0.6
    if kind == "shaker":
        d = 0.08
        return butter_filter(rng.standard_normal(int(d * SR)), "high", 3800, 2) * env_ad(int(d * SR), 0.006, 0.068, 2.0) * 0.28
    if kind == "chitin":
        return modal_ping(0.065, [(1850, 0.32, 0.015), (3200, 0.22, 0.01)]) * 0.42
    # tick
    return modal_ping(0.04, [(2800, 0.26, 0.009), (1200, 0.16, 0.012)]) * 0.38


def apply_seamless_crossfade(x: np.ndarray, xf_sec: float) -> np.ndarray:
    """Wrap tail into head with equal-power crossfade so loop seam is click-free."""
    xf = int(round(xf_sec * SR))
    total = x.shape[0]
    if xf <= 0 or total <= xf * 2:
        return x
    body_len = total - xf
    out = x[:body_len].copy()
    tail = x[body_len:]
    theta = np.linspace(0.0, math.pi * 0.5, xf)[:, None]
    out[:xf] = out[:xf] * np.sin(theta) + tail * np.cos(theta)
    return out


def render_bgm_track(track: dict, rng: np.random.Generator) -> np.ndarray:
    tid = track["id"]
    bpm = float(track["bpm"])
    beat = 60.0 / bpm
    is_loop = bool(track.get("loop", True))
    xf_sec = float(track.get("crossfadeSec", 1.8)) if is_loop else 0.0
    target_dur = float(track.get("fallbackLoopSec", 16.0))
    total_dur = target_dur + (xf_sec if is_loop else 0.0)
    n = int(round(total_dur * SR))
    root, iv = parse_scale(track["key"])
    buf = np.zeros((n, 2), dtype=np.float64)

    # Mood / character profile per track ID
    is_boss = tid.startswith("bgm_boss_")
    is_combat = is_boss or tid in ("bgm_overgrowth", "bgm_underdocks", "bgm_hive", "bgm_glory", "bgm_elite")

    # 1. Chord progression (bars of 4 beats)
    bar_s = beat * 4.0
    num_bars = max(1, int(math.ceil(total_dur / bar_s)))
    if tid in ("bgm_victory",):
        prog_roots = [0, 3, 4, 0]
        bright = 1850.0
    elif tid in ("bgm_defeat",):
        prog_roots = [0, 5, 3, 0]
        bright = 560.0
    elif tid in ("bgm_ancient", "bgm_rest", "bgm_treasure"):
        prog_roots = [0, 4, 3, 1]
        bright = 1150.0 if tid == "bgm_treasure" else 760.0
    elif is_boss:
        prog_roots = [0, 5, 6, 4]
        bright = 1480.0
    elif is_combat:
        prog_roots = [0, 6, 5, 3]
        bright = 1150.0
    elif tid == "bgm_shop":
        prog_roots = [0, 3, 4, 1]
        bright = 1280.0
    elif tid == "bgm_event":
        prog_roots = [0, 1, 5, 4]
        bright = 920.0
    else:  # title, lobby
        prog_roots = [0, 5, 3, 4]
        bright = 880.0 if tid == "bgm_title" else 1020.0

    # Render harmonic pad / organ / strings bed
    for b in range(num_bars):
        deg = prog_roots[b % len(prog_roots)]
        chord = [
            scale_midi(root, iv, deg, 0),
            scale_midi(root, iv, deg, 1),
            scale_midi(root, iv, deg + 2, 1),
            scale_midi(root, iv, deg + 4, 1),
        ]
        st_s = b * bar_s
        pad_d = bar_s * 1.12
        if tid == "bgm_defeat" and b == num_bars - 1:
            pad_d = max(0.5, total_dur - st_s)
        pad = synth_pad_chord(pad_d, chord, brightness=bright, detune_cents=9.0 if is_boss else 6.5,
                              attack=0.35 if is_combat else 0.75, release=0.75 if is_loop else 1.2)
        mix_into(buf, pad, int(st_s * SR), 0.34 if is_combat else 0.42)

    # 2. Sub-bass / cello ostinato pulse
    if tid not in ("bgm_ancient", "bgm_defeat"):
        step = beat * (0.5 if is_boss or tid == "bgm_elite" else 1.0)
        num_steps = int(total_dur / step)
        for s_idx in range(num_steps):
            st_s = s_idx * step
            b = int(st_s / bar_s)
            deg = prog_roots[b % len(prog_roots)]
            # Drive octave jumps on intense combat
            oct_off = 0 if (s_idx % 2 == 0 or not is_combat) else 1
            if tid == "bgm_shop" and s_idx % 2 == 1:
                hz = midi_to_hz(scale_midi(root, iv, deg + 4, 0))
            else:
                hz = midi_to_hz(scale_midi(root, iv, deg, oct_off))
            tau = step * (0.72 if is_combat else 1.1)
            bass = synth_plucked_note(hz, min(tau * 2.2, 1.4), brightness=420.0 if not is_boss else 680.0, decay_tau=tau)
            gain = 0.28 if is_combat else 0.19
            if tid == "bgm_rest":
                gain = 0.14
            mix_into(buf, pan_mono(bass, -0.05), int(st_s * SR), gain)

    # 3. Percussion & signature world texture
    if is_combat:
        sub_step = beat * 0.5
        n_sub = int(total_dur / sub_step)
        for i in range(n_sub):
            st_s = i * sub_step
            pos8 = i % 8
            if pos8 in (0, 4) or (is_boss and pos8 in (3, 6)):
                kind = "taiko" if (is_boss or tid in ("bgm_elite", "bgm_overgrowth", "bgm_glory")) else "frame"
                hit = synth_drum_hit(kind, rng)
                mix_into(buf, pan_mono(hit, -0.08 if pos8 == 0 else 0.08), int(st_s * SR), 0.34 if is_boss else 0.26)
            if tid in ("bgm_underdocks", "bgm_boss_underdocks") and pos8 in (2, 6):
                mix_into(buf, pan_mono(synth_drum_hit("anvil", rng), 0.32), int(st_s * SR), 0.19)
            if tid in ("bgm_hive", "bgm_boss_hive") and pos8 % 2 == 1:
                mix_into(buf, pan_mono(synth_drum_hit("chitin", rng), rng.uniform(-0.4, 0.4)), int(st_s * SR), 0.24)
            if tid in ("bgm_overgrowth", "bgm_boss_overgrowth") and pos8 in (1, 3, 5, 7):
                mix_into(buf, pan_mono(synth_drum_hit("shaker", rng), 0.35 if pos8 % 4 == 1 else -0.35), int(st_s * SR), 0.22)
            if tid in ("bgm_elite", "bgm_glory", "bgm_boss_glory") and pos8 in (2, 6):
                mix_into(buf, pan_mono(synth_drum_hit("tick", rng), 0.25), int(st_s * SR), 0.26)
    elif tid == "bgm_lobby":
        for i in range(int(total_dur / (beat * 0.5))):
            if i % 2 == 0 or i % 8 == 7:
                mix_into(buf, pan_mono(synth_drum_hit("tick", rng), 0.22 if i % 4 == 0 else -0.22), int(i * beat * 0.5 * SR), 0.16)
    elif tid == "bgm_shop":
        for i in range(int(total_dur / (beat * 0.5))):
            if i % 4 == 2:
                mix_into(buf, pan_mono(synth_drum_hit("shaker", rng), 0.2), int(i * beat * 0.5 * SR), 0.18)

    # 4. Melodic motif / arpeggio lead voice
    motif_step = beat * (0.5 if tid in ("bgm_lobby", "bgm_shop", "bgm_treasure", "bgm_glory", "bgm_boss_hive", "bgm_boss_glory") else 1.0)
    arp_patterns = {
        "bgm_title": [0, 2, 4, 3, 1, 0],
        "bgm_lobby": [0, 2, 4, 7, 4, 2, 3, 1],
        "bgm_overgrowth": [0, 1, 3, 2, 0, 4, 3, 1],
        "bgm_underdocks": [0, 2, 1, 4, 3, 0, 2, 6],
        "bgm_hive": [0, 1, 4, 3, 6, 4, 1, 0],
        "bgm_glory": [0, 2, 4, 6, 7, 6, 4, 2],
        "bgm_elite": [0, 4, 3, 4, 5, 4, 2, 1],
        "bgm_boss_overgrowth": [0, 1, 4, 5, 4, 1, 3, 0],
        "bgm_boss_underdocks": [0, 2, 4, 6, 5, 4, 2, 1],
        "bgm_boss_hive": [0, 3, 1, 4, 6, 3, 5, 2],
        "bgm_boss_glory": [0, 4, 6, 7, 6, 4, 3, 2],
        "bgm_ancient": [0, 4, 7, 4],
        "bgm_shop": [0, 2, 4, 5, 4, 2, 3, 1],
        "bgm_rest": [0, 2, 4, 2, 6, 4],
        "bgm_event": [0, 3, 1, 4, 6, 3],
        "bgm_treasure": [0, 2, 4, 6, 7, 4, 2, 1],
        "bgm_victory": [0, 2, 4, 7, 9, 7, 4, 7],
        "bgm_defeat": [4, 2, 1, 0],
    }
    pat = arp_patterns.get(tid, [0, 2, 4, 2])
    n_mel = int(total_dur / motif_step)
    for i in range(n_mel):
        st_s = i * motif_step
        if tid == "bgm_defeat" and st_s > total_dur * 0.65:
            break
        if tid == "bgm_victory" and st_s > total_dur * 0.72:
            break
        if tid == "bgm_ancient" and i % 2 == 1:
            continue
        deg = pat[i % len(pat)]
        bar_deg = prog_roots[int(st_s / bar_s) % len(prog_roots)]
        hz = midi_to_hz(scale_midi(root, iv, bar_deg + deg, 2))
        if tid in ("bgm_title", "bgm_ancient", "bgm_treasure", "bgm_boss_glory", "bgm_victory", "bgm_defeat"):
            note = synth_bell_note(hz, min(motif_step * 2.8, 2.2), mod_idx=1.1 if tid != "bgm_defeat" else 1.8, tau=0.85)
            gain = 0.16 if tid != "bgm_ancient" else 0.14
        else:
            note = synth_plucked_note(hz, min(motif_step * 2.0, 1.1), brightness=2100.0 if not is_combat else 2600.0, decay_tau=0.45)
            gain = 0.21 if tid in ("bgm_lobby", "bgm_shop", "bgm_rest") else 0.17
        p = 0.35 * math.sin(i * 0.9)
        mix_into(buf, pan_mono(note, p), int(st_s * SR), gain)

    # 5. Subtle environmental bed
    if tid in ("bgm_rest",):
        # Gentle campfire crackles
        for _ in range(int(total_dur * 5.5)):
            pos = int(rng.uniform(0.0, total_dur - 0.02) * SR)
            ln = int(rng.uniform(0.002, 0.009) * SR)
            pop = butter_filter(rng.standard_normal(ln), "high", 2600, 2) * env_ad(ln, 0.0005, ln / SR * 0.9, 3.0)
            mix_into(buf, pan_mono(pop * rng.uniform(0.05, 0.16), rng.uniform(-0.6, 0.6)), pos)
    elif tid in ("bgm_title", "bgm_overgrowth", "bgm_underdocks", "bgm_defeat"):
        air = butter_filter(pink_noise(n, rng), "band", (180, 620), 2)
        mod = 0.6 + 0.4 * np.sin(2 * math.pi * (1.0 / max(total_dur, 4.0)) * np.arange(n) / SR)
        buf += np.stack([air * mod, np.roll(air, 420) * mod], axis=1) * 0.045

    # 6. Ending bell for Victory / Defeat stingers
    if tid == "bgm_victory":
        for idx, m in enumerate([scale_midi(root, iv, 0, 2), scale_midi(root, iv, 2, 2), scale_midi(root, iv, 4, 2), scale_midi(root, iv, 0, 3)]):
            bell = synth_bell_note(midi_to_hz(m), 3.6, mod_idx=0.95, tau=1.5)
            mix_into(buf, pan_mono(bell * 0.24, -0.3 + idx * 0.2), int((idx * 0.16 + 0.1) * SR))
    elif tid == "bgm_defeat":
        toll = modal_ping(min(6.0, total_dur), [(midi_to_hz(root), 0.55, 2.8), (midi_to_hz(root + 6), 0.28, 2.0), (midi_to_hz(root + 12), 0.25, 1.8)])
        mix_into(buf, ensure_stereo(toll * 0.46), 0)

    # 7. Cathedral/chamber stereo reverb
    wet = 0.34 if not is_combat else 0.24
    size = 1.25 if tid in ("bgm_title", "bgm_ancient", "bgm_glory", "bgm_boss_glory", "bgm_defeat") else 0.95
    buf = simple_reverb(buf, wet=wet, decay=0.62, size=size)

    # 8. Loop seam handling or stinger natural fade-out
    if is_loop:
        buf = apply_seamless_crossfade(buf, xf_sec)
    else:
        buf = micro_fades(buf, 12.0, 1400.0)

    return normalize_rms_soft(buf, target_rms_db=-16.5, ceiling_db=-1.8)


# ---------------------------------------------------------------------------
# Main Runner
# ---------------------------------------------------------------------------

def main() -> int:
    parser = argparse.ArgumentParser(description="Synthesize 55 SFX + 18 fallback BGM Vorbis .ogg files.")
    parser.add_argument("--sfx-only", action="store_true", help="Only regenerate SFX files.")
    parser.add_argument("--bgm-only", action="store_true", help="Only regenerate fallback BGM files.")
    parser.add_argument("--only-id", type=str, default="", help="Regenerate a single SFX or BGM ID.")
    args = parser.parse_args()

    sfx_data = json.loads(SFX_MANIFEST.read_text(encoding="utf-8"))
    bgm_data = json.loads(BGM_MANIFEST.read_text(encoding="utf-8"))
    sfx_gens = build_sfx_generators()

    cues = sfx_data["cues"]
    tracks = bgm_data["tracks"]

    # Validate manifest matches our synthesizer dictionary
    missing = [c["id"] for c in cues if c["id"] not in sfx_gens]
    if missing:
        print(f"[ERROR] Missing SFX DSP functions: {missing}")
        return 1

    SFX_DIR.mkdir(parents=True, exist_ok=True)
    BGM_DIR.mkdir(parents=True, exist_ok=True)

    with tempfile.TemporaryDirectory(prefix="sts2_audio_tmp_") as td:
        tmp_dir = Path(td)

        if not args.bgm_only:
            count_sfx = 0
            for idx, cue in enumerate(cues):
                cid = cue["id"]
                if args.only_id and args.only_id != cid:
                    continue
                rng = np.random.default_rng(10000 + idx * 7919)
                wav = sfx_gens[cid](rng)
                if cue.get("channels", 1) == 2:
                    wav = ensure_stereo(wav)
                else:
                    if wav.ndim == 2:
                        wav = 0.5 * (wav[:, 0] + wav[:, 1])
                wav = normalize_peak(wav, target_db=-6.0)
                out_ogg = SFX_DIR / cue["filename"]
                encode_ogg_from_array(wav, out_ogg, tmp_dir, quality=5, loudnorm_lufs=None)
                count_sfx += 1
            print(f"[OK] Synthesized {count_sfx} SFX .ogg files -> {SFX_DIR}")

        if not args.sfx_only:
            count_bgm = 0
            for idx, track in enumerate(tracks):
                tid = track["id"]
                if args.only_id and args.only_id != tid:
                    continue
                rng = np.random.default_rng(50000 + idx * 65537)
                wav = render_bgm_track(track, rng)
                out_ogg = BGM_DIR / track["filename"]
                encode_ogg_from_array(wav, out_ogg, tmp_dir, quality=5, loudnorm_lufs=-14.0)
                count_bgm += 1
                print(f"  [BGM] {tid:22s} | {track['bpm']:3d} BPM | {track['key']:24s} | loop={str(track['loop']):5s} -> {out_ogg.name}")
            print(f"[OK] Synthesized {count_bgm} fallback BGM .ogg files -> {BGM_DIR}")

    return 0


if __name__ == "__main__":
    raise SystemExit(main())
