"""Tier 3 Binaural BRIR & Perceptual Auralization Validation against BRAS (CR2, CR3, CR4).

    uv run --project validation python -I validation/binaural.py --scene all [--rerun]

Compares Seiche's binaural mode (`--receiver binaural`) against BRAS FABIAN dummy-head
measurements (`CR*_BRIRs.sofa`, 5 sources x 7 head yaw orientations = 35 stereo BRIRs/room)
and against BRAS's reference music & noise-pulse auralizations (`string_CR*.wav`, `noise_CR*.wav`).

Writes:
  - validation/reports/<scene>-binaural.md, <scene>-binaural.json, <scene>-binaural.png
  - validation/reports/tier3-summary.md, tier3-summary.json
  - validation/generated/<scene>/auralizations/{string,noise}_<scene>_{default,hq}.wav
"""

from __future__ import annotations

import argparse
import datetime
import json
import math
import os

os.environ.setdefault("MPLCONFIGDIR", "/tmp/mpl_seiche")
import shutil
import subprocess
import sys
import time
from pathlib import Path

import h5py
import matplotlib

matplotlib.use("Agg")
import matplotlib.pyplot as plt  # noqa: E402
import numpy as np  # noqa: E402
import soundfile as sf  # noqa: E402
from scipy import signal  # noqa: E402

sys.path.insert(0, str(Path(__file__).resolve().parent))
sys.path.insert(0, str(Path(__file__).resolve().parent / "bras"))
import metrics  # noqa: E402
from scenes import (  # noqa: E402
    BRAS_CITATION,
    OCTAVE_BANDS_HZ,
    REPO_DIR,
    REPORTS_DIR,
    SCENES,
    SEICHE_CLI,
    find_one,
    generated_scene_dir,
    scene_folder,
    verify_scene_physics_parity,
)

SAMPLE_RATE = 44100
HATO_ANGLES_DEG = (-44, -30, -16, 0, 16, 30, 44)
#: Base yaw in Seiche coordinates (0 deg = +X, 90 deg = +Y) corresponding to HATO = 0 deg in BRAS.
#: For CR2-CR4, HATO = 0 deg faces central loudspeaker LS7 (CR2: -90 deg, CR3/CR4: 180 deg).
#: For CR1, BRAS rotates FABIAN to face each source directly (LS1: 313.0 deg, LS2: 259.2 deg).
BASE_YAW_DEG: dict[str, float | dict[str, float]] = {
    "CR1": {"LS1": 313.0, "LS2": 259.2},
    "CR2": -90.0,
    "CR3": 180.0,
    "CR4": 180.0,
}

COMMON_FLAGS = ["--method", "ray", "--receiver", "binaural", "--mesh-simplification", "off",
                "--seed", "1", "--air-absorption", "on"]
CONFIGS = {
    "default": ["--max-order", "3", "--n-rays", "10000"],
    "hq": ["--max-order", "6", "--n-rays", "200000"],
}

# 24 Bark critical-band edges (Zwicker, 50 Hz .. 15500 Hz)
BARK_EDGES_HZ = (
    50, 100, 200, 300, 400, 510, 630, 770, 920, 1080, 1270, 1480,
    1720, 2000, 2320, 2700, 3150, 3700, 4400, 5300, 6400, 7700, 9500, 12000, 15500,
)


def brir_sofa_path(scene_id: str) -> Path:
    return scene_folder(scene_id) / "BRIRs" / f"{scene_id}_BRIRs.sofa"


def cli_climate_flags(scene_id: str) -> list[str]:
    help_out = subprocess.run([str(SEICHE_CLI), "--help"], capture_output=True, text=True)
    flags = []
    scene = SCENES[scene_id]
    if "--temperature" in help_out.stdout:
        flags += ["--temperature", f"{scene.temperature_c}"]
    if "--humidity" in help_out.stdout:
        flags += ["--humidity", f"{scene.humidity_percent}"]
    return flags


def read_measured_brirs(scene_id: str) -> dict:
    """Load selected HATO angles and all 5 emitters (LS3..LS7) from CR*_BRIRs.sofa."""
    with h5py.File(brir_sofa_path(scene_id), "r") as f:
        ir = f["Data.IR"][()]  # (45, 2, 5, N)
        fs = int(f["Data.SamplingRate"][()][0])
        listener_pos = f["ListenerPosition"][()][0].astype(float).tolist()
        views = f["ListenerView"][()][:, 0].astype(float)
        emitters = np.squeeze(f["EmitterPosition"][()]).astype(float)
        emitter_ids = [int(v) for v in np.ravel(f["EmitterID"][()])]

    brirs = {}
    for hato in HATO_ANGLES_DEG:
        vi = int(np.argmin(np.abs(views - hato)))
        if abs(views[vi] - hato) > 0.5:
            raise SystemExit(f"{scene_id}: HATO {hato} deg not found in ListenerView")
        for ei, eid in enumerate(emitter_ids):
            # Shape (N, 2): column 0 = Left ear, column 1 = Right ear
            stereo = np.column_stack([ir[vi, 0, ei], ir[vi, 1, ei]])
            brirs[(f"LS{eid}", hato)] = stereo

    sources = {f"LS{eid}": emitters[ei].round(4).tolist() for ei, eid in enumerate(emitter_ids)}
    return {"brirs": brirs, "fs": fs, "listener_pos": listener_pos, "sources": sources}


def _listener_name(scene_id: str, sname: str | None, hato: int) -> str:
    tag = f"HATO{hato:+d}".replace("+", "p").replace("-", "m")
    if isinstance(BASE_YAW_DEG[scene_id], dict) and sname is not None:
        return f"MP6_{sname}_{tag}"
    return f"MP6_{tag}"


def prepare_binaural_room_file(scene_id: str, meta: dict) -> Path:
    """Build <scene>_binaural_fitted.room sharing <scene>_fitted.room's surfaceMaterials."""
    scene_dir = generated_scene_dir(scene_id)
    fitted_room = json.loads((scene_dir / f"{scene_id}_fitted.room").read_text(encoding="utf-8"))

    points = []
    for sname, pos in meta["sources"].items():
        points.append({
            "surfacePoint": dict(zip("xyz", pos, strict=True)),
            "normal": {"x": 0.0, "y": 0.0, "z": 1.0},
            "distance": 0.0,
            "color": [1.0, 0.35, 0.2],
            "pointType": "source",
            "name": sname,
            "volume": 1.0,
            "audioFile": "",
            "orientationYaw": 0.0,
        })

    base_yaw = BASE_YAW_DEG[scene_id]
    lpos = meta["listener_pos"]
    if isinstance(base_yaw, dict):
        for sname in meta["sources"]:
            syaw = base_yaw[sname]
            for hato in HATO_ANGLES_DEG:
                points.append({
                    "surfacePoint": dict(zip("xyz", lpos, strict=True)),
                    "normal": {"x": 0.0, "y": 0.0, "z": 1.0},
                    "distance": 0.0,
                    "color": [0.2, 0.55, 1.0],
                    "pointType": "listener",
                    "name": _listener_name(scene_id, sname, hato),
                    "volume": 1.0,
                    "audioFile": "",
                    "orientationYaw": float(syaw + hato),
                })
    else:
        for hato in HATO_ANGLES_DEG:
            points.append({
                "surfacePoint": dict(zip("xyz", lpos, strict=True)),
                "normal": {"x": 0.0, "y": 0.0, "z": 1.0},
                "distance": 0.0,
                "color": [0.2, 0.55, 1.0],
                "pointType": "listener",
                "name": _listener_name(scene_id, None, hato),
                "volume": 1.0,
                "audioFile": "",
                "orientationYaw": float(base_yaw + hato),
            })

    binaural_room = dict(fitted_room)
    binaural_room["placedPoints"] = points
    out_path = scene_dir / f"{scene_id}_binaural_fitted.room"
    out_path.write_text(json.dumps(binaural_room, indent=1) + "\n", encoding="utf-8")
    return out_path


def render_binaural(scene_id: str, room_path: Path, config: str, rerun: bool) -> tuple[Path, float | None, dict]:
    scene_dir = generated_scene_dir(scene_id)
    active_flags = [*COMMON_FLAGS, *cli_climate_flags(scene_id)]
    parity = verify_scene_physics_parity(scene_id, room_path, "fitted", active_flags)
    out_dir = scene_dir / "runs" / f"binaural-fitted-{config}"
    if out_dir.exists() and not rerun:
        return out_dir, None, parity
    shutil.rmtree(out_dir, ignore_errors=True)
    cmd = [str(SEICHE_CLI), "--project", str(room_path), "--output", str(out_dir),
           *active_flags, *CONFIGS[config]]
    started = time.perf_counter()
    subprocess.run(cmd, check=True, capture_output=True, text=True)
    return out_dir, time.perf_counter() - started, parity


def read_simulated_brirs(scene_id: str, run_dir: Path, sources: list[str]) -> tuple[dict, int]:
    out = {}
    fs_out = SAMPLE_RATE
    for sname in sources:
        for hato in HATO_ANGLES_DEG:
            lname = _listener_name(scene_id, sname, hato)
            data, fs = sf.read(run_dir / f"{lname}_from_{sname}.wav", always_2d=True)
            out[(sname, hato)] = data
            fs_out = fs
    return out, fs_out


# ---------------------------------------------------------------------------
# Binaural & Perceptual Metrics
# ---------------------------------------------------------------------------

def direct_onset_index(stereo: np.ndarray, fs: int) -> int:
    """Earliest direct-sound onset across both ears using -18 dB relative to early peak."""
    # Restrict search to first 150 ms so a loud cluster never masks direct onset
    early_len = min(len(stereo), int(0.15 * fs))
    mono_env = np.maximum(np.abs(stereo[:early_len, 0]), np.abs(stereo[:early_len, 1]))
    pk = float(np.max(mono_env))
    if pk <= 1e-12:
        return 0
    thresh = pk * (10.0 ** (-18.0 / 20.0))
    idx = np.nonzero(mono_env >= thresh)[0]
    return int(idx[0]) if len(idx) else 0


def compute_direct_itd_ms(stereo: np.ndarray, fs: int, expected_geom_s: float | None = None) -> float:
    """Direct-sound ITD (t_left - t_right, ms; >0 when source is toward right ear)."""
    if expected_geom_s is not None:
        center = int(expected_geom_s * fs)
        i0 = max(0, center - int(0.0025 * fs))
        i1 = min(len(stereo), center + int(0.0040 * fs))
        # Refine around earliest arrival inside geometric window
        sub = stereo[i0:i1]
        if len(sub) > 16 and np.max(np.abs(sub)) > 1e-9:
            onset = i0 + direct_onset_index(sub, fs)
        else:
            onset = direct_onset_index(stereo, fs)
    else:
        onset = direct_onset_index(stereo, fs)

    w0 = max(0, onset - int(0.0010 * fs))
    w1 = min(len(stereo), onset + int(0.0030 * fs))
    seg_l = stereo[w0:w1, 0]
    seg_r = stereo[w0:w1, 1]
    if len(seg_l) < 16 or np.max(np.abs(seg_l)) < 1e-12 or np.max(np.abs(seg_r)) < 1e-12:
        return 0.0

    b, a = signal.butter(4, 1500.0 / (0.5 * fs), btype="low")
    win = np.hanning(len(seg_l))
    lp_l = signal.filtfilt(b, a, seg_l * win, padlen=min(12, len(seg_l) - 1))
    lp_r = signal.filtfilt(b, a, seg_r * win, padlen=min(12, len(seg_r) - 1))

    up = 16
    up_l = signal.resample(lp_l, len(lp_l) * up)
    up_r = signal.resample(lp_r, len(lp_r) * up)
    max_lag = int(0.0012 * fs * up)  # physical max ITD < 1.2 ms
    cc = signal.correlate(up_l, up_r, mode="full")
    mid = len(up_l) - 1
    lo, hi = max(0, mid - max_lag), min(len(cc), mid + max_lag + 1)
    lag = (lo + int(np.argmax(cc[lo:hi]))) - mid
    return 1e3 * lag / (fs * up)


def compute_early_ild_db(stereo: np.ndarray, fs: int, onset: int) -> np.ndarray:
    """Direct + very-early (4.5 ms) ILD = 10*log10(E_right / E_left) per octave band 125..4000 Hz."""
    w0 = max(0, onset - int(0.0008 * fs))
    w1 = min(len(stereo), onset + int(0.0045 * fs))
    pad = int(0.015 * fs)
    buf_l = np.zeros(w1 - w0 + 2 * pad)
    buf_r = np.zeros(w1 - w0 + 2 * pad)
    buf_l[pad : pad + (w1 - w0)] = stereo[w0:w1, 0]
    buf_r[pad : pad + (w1 - w0)] = stereo[w0:w1, 1]
    bl, _ = metrics.band_signals(buf_l, fs, 1, (125, 4000))
    br, _ = metrics.band_signals(buf_r, fs, 1, (125, 4000))
    el = np.sum(bl.time ** 2, axis=-1)
    er = np.sum(br.time ** 2, axis=-1)
    return 10.0 * np.log10(np.maximum(er, 1e-30) / np.maximum(el, 1e-30))


def compute_band_iacc_and_coherence(stereo: np.ndarray, fs: int, onset: int) -> dict:
    """ISO 3382-1 IACC_early (0..80 ms), IACC_late (80..750 ms), and zero-lag late coherence per band."""
    bl, _ = metrics.band_signals(stereo[:, 0], fs, 1, (125, 4000))
    br, _ = metrics.band_signals(stereo[:, 1], fs, 1, (125, 4000))

    e0, e1 = onset, min(bl.n_samples, onset + int(0.080 * fs))
    l0, l1 = min(bl.n_samples, onset + int(0.080 * fs)), min(bl.n_samples, onset + int(0.750 * fs))
    max_lag = int(0.001 * fs)

    def max_abs_ccf(sl: np.ndarray, sr: np.ndarray) -> float:
        denom = math.sqrt(float(np.sum(sl ** 2) * np.sum(sr ** 2)))
        if denom < 1e-30 or len(sl) < 2 * max_lag + 2:
            return 0.0
        cc = signal.correlate(sl, sr, mode="full")
        mid = len(sl) - 1
        return float(np.max(np.abs(cc[mid - max_lag : mid + max_lag + 1])) / denom)

    def zero_lag_coh(sl: np.ndarray, sr: np.ndarray) -> float:
        denom = math.sqrt(float(np.sum(sl ** 2) * np.sum(sr ** 2)))
        return float(np.sum(sl * sr) / denom) if denom > 1e-30 else 0.0

    iacc_e, iacc_l, coh_l = [], [], []
    for b in range(len(OCTAVE_BANDS_HZ)):
        iacc_e.append(max_abs_ccf(bl.time[b, e0:e1], br.time[b, e0:e1]))
        iacc_l.append(max_abs_ccf(bl.time[b, l0:l1], br.time[b, l0:l1]))
        coh_l.append(zero_lag_coh(bl.time[b, l0:l1], br.time[b, l0:l1]))

    return {
        "iacc_early": np.array(iacc_e),
        "iacc_late": np.array(iacc_l),
        "coherence_late": np.array(coh_l),
    }


def analyse_brir_set(brirs: dict, fs: int, listener_pos: list[float],
                     sources: dict[str, list[float]], temp_c: float,
                     measured: bool = False) -> dict:
    c = 331.3 * math.sqrt(1.0 + temp_c / 273.15)
    out = {}
    for (sname, hato), stereo in brirs.items():
        dist = float(np.linalg.norm(np.subtract(sources[sname], listener_pos)))
        # BRAS SOFA BRIRs have a shared pre-delay trimmed (~1.25 ms onset); simulated BRIRs arrive at dist/c.
        geom_s = None if measured else (dist / c)
        onset = direct_onset_index(stereo, fs)
        itd_ms = compute_direct_itd_ms(stereo, fs, expected_geom_s=geom_s)
        ild_db = compute_early_ild_db(stereo, fs, onset)
        iacc = compute_band_iacc_and_coherence(stereo, fs, onset)
        spec_l = metrics.spectral_profile_rel_1k_db(stereo[:, 0], fs)
        spec_r = metrics.spectral_profile_rel_1k_db(stereo[:, 1], fs)
        spec_avg = {k: 0.5 * (spec_l[k] + spec_r[k]) for k in spec_l}
        out[(sname, hato)] = {
            "itd_ms": itd_ms,
            "ild_db": ild_db,
            "iacc_early": iacc["iacc_early"],
            "iacc_late": iacc["iacc_late"],
            "coherence_late": iacc["coherence_late"],
            "spectrum_rel_1k_db": spec_avg,
        }
    return out


# ---------------------------------------------------------------------------
# Perceptual Auralization Rendering & Objective Audio Comparison
# ---------------------------------------------------------------------------

def bark_spectrum_db(stereo: np.ndarray, fs: int) -> np.ndarray:
    """Power in 24 Zwicker Bark critical bands (average of L & R), relative to ~1 kHz Bark band (8), dB."""
    n_fft = 1 << (min(len(stereo), fs * 15) - 1).bit_length()
    p_l = np.abs(np.fft.rfft(stereo[:n_fft, 0], n=n_fft)) ** 2
    p_r = np.abs(np.fft.rfft(stereo[:n_fft, 1], n=n_fft)) ** 2
    power = 0.5 * (p_l + p_r)
    freqs = np.fft.rfftfreq(n_fft, 1.0 / fs)
    bands = []
    for lo, hi in zip(BARK_EDGES_HZ[:-1], BARK_EDGES_HZ[1:]):
        mask = (freqs >= lo) & (freqs < hi)
        bands.append(10.0 * math.log10(max(float(np.sum(power[mask])), 1e-30)))
    arr = np.array(bands)
    return arr - arr[8]  # band 8 = 920..1080 Hz


def multi_res_stft_distance_db(sim_st: np.ndarray, ref_st: np.ndarray, fs: int) -> float:
    """Time-aligned, 1-kHz-gain-matched multi-resolution log-STFT spectral convergence distance (dB)."""
    n = min(len(sim_st), len(ref_st))
    sim = sim_st[:n].copy()
    ref = ref_st[:n].copy()

    # Coarse time alignment via envelope cross-correlation (+/- 80 ms covers room time-of-flight)
    max_shift = int(0.080 * fs)
    env_s = np.abs(sim[:, 0]) + np.abs(sim[:, 1])
    env_r = np.abs(ref[:, 0]) + np.abs(ref[:, 1])
    cc = signal.correlate(env_s[: min(n, fs * 4)], env_r[: min(n, fs * 4)], mode="full")
    mid = min(n, fs * 4) - 1
    shift = (mid - max_shift + int(np.argmax(cc[mid - max_shift : mid + max_shift + 1]))) - mid
    if shift > 0:
        sim = sim[shift:]
        ref = ref[: len(sim)]
    elif shift < 0:
        ref = ref[-shift:]
        sim = sim[: len(ref)]

    # Match midband (500-2000 Hz) RMS so overall volume normalization doesn't masquerade as timbre error
    b, a = signal.butter(4, [500.0 / (0.5 * fs), 2000.0 / (0.5 * fs)], btype="band")
    rms_s = math.sqrt(float(np.mean(signal.filtfilt(b, a, sim[:, 0]) ** 2 + signal.filtfilt(b, a, sim[:, 1]) ** 2)))
    rms_r = math.sqrt(float(np.mean(signal.filtfilt(b, a, ref[:, 0]) ** 2 + signal.filtfilt(b, a, ref[:, 1]) ** 2)))
    if rms_s > 1e-12:
        sim *= rms_r / rms_s

    errs = []
    for n_per_seg in (512, 1024, 2048):
        for ch in (0, 1):
            f_ax, _, Zs = signal.stft(sim[:, ch], fs=fs, nperseg=n_per_seg, noverlap=n_per_seg // 2)
            _, _, Zr = signal.stft(ref[:, ch], fs=fs, nperseg=n_per_seg, noverlap=n_per_seg // 2)
            f_mask = (f_ax >= 60.0) & (f_ax <= 16000.0)
            ms = np.abs(Zs[f_mask])
            mr = np.abs(Zr[f_mask])
            floor = 1e-4 * float(np.max(mr))
            active = mr > floor
            if np.any(active):
                diff_db = 20.0 * np.log10(np.maximum(ms[active], floor)) - 20.0 * np.log10(mr[active])
                errs.append(float(np.sqrt(np.mean(diff_db ** 2))))
    return float(np.mean(errs)) if errs else float("nan")


def evaluate_auralizations(scene_id: str, sim_brirs: dict, meas_brirs: dict, sim_fs: int, config: str) -> dict:
    """Convolve HATO=0 simulated BRIRs with BRAS anechoic StringQuartet & NoisePulses and score vs measured WAVs."""
    anechoic_dir = find_one("4 Additional data/Audio/AnechoicAudio")
    ref_dir = find_one("4 Additional data/Audio/Auralization")
    out_dir = generated_scene_dir(scene_id) / "auralizations"
    out_dir.mkdir(parents=True, exist_ok=True)

    avail_sources = sorted({s for s, _ in sim_brirs})
    primary_src = "LS7" if "LS7" in avail_sources else avail_sources[-1]
    quartet_sources = ("LS3", "LS4", "LS5", "LS6") if all(
        f"LS{k}" in avail_sources for k in (3, 4, 5, 6)
    ) else tuple(avail_sources[i % len(avail_sources)] for i in range(4))

    # 1. String Quartet (4 channels -> quartet_sources at HATO 0)
    sq, sq_fs = sf.read(anechoic_dir / "StringQuartet_4channel.wav", always_2d=True)
    target_len_sq = 13 * sq_fs
    if len(sq) < target_len_sq:
        sq = np.vstack([sq, np.zeros((target_len_sq - len(sq), sq.shape[1]))])
    else:
        sq = sq[:target_len_sq]

    def render_quartet(brirs: dict) -> np.ndarray:
        y = np.zeros((target_len_sq, 2), dtype=np.float64)
        for ch_idx, sname in enumerate(quartet_sources):
            h = brirs[(sname, 0)]
            y[:, 0] += signal.fftconvolve(sq[:, ch_idx], h[:, 0])[:target_len_sq]
            y[:, 1] += signal.fftconvolve(sq[:, ch_idx], h[:, 1])[:target_len_sq]
        return y

    y_sq = render_quartet(sim_brirs)
    ref_sq_path = ref_dir / f"string_{scene_id}.wav"
    ref_sq = sf.read(ref_sq_path, always_2d=True)[0] if ref_sq_path.exists() else render_quartet(meas_brirs)
    # Peak-normalize saved listening WAV cleanly to 0.90 while keeping relative stereo balance
    pk_sq = max(float(np.max(np.abs(y_sq))), 1e-12)
    sf.write(out_dir / f"string_{scene_id}_{config}.wav", (0.90 / pk_sq) * y_sq, sq_fs, subtype="FLOAT")

    bark_sim_sq = bark_spectrum_db(y_sq, sq_fs)
    bark_ref_sq = bark_spectrum_db(ref_sq, sq_fs)
    bark_rms_sq = float(np.sqrt(np.mean((bark_sim_sq - bark_ref_sq) ** 2)))
    stft_err_sq = multi_res_stft_distance_db(y_sq, ref_sq, sq_fs)

    # 2. Noise Pulses (first channel -> primary_src at HATO 0, matching renderAuralizations.m `x(:,1)`)
    np_path = anechoic_dir / f"NoisePulses{scene_id}_1channel.wav"
    if not np_path.exists():
        np_path = anechoic_dir / "NoisePulsesCR2_1channel.wav"
    np_sig, np_fs = sf.read(np_path, always_2d=True)
    np_sig = np_sig[:, :1]
    target_len_np = 5 * np_fs
    if len(np_sig) < target_len_np:
        np_sig = np.vstack([np_sig, np.zeros((target_len_np - len(np_sig), 1))])
    else:
        np_sig = np_sig[:target_len_np]

    def render_noise(brirs: dict) -> np.ndarray:
        hp = brirs[(primary_src, 0)]
        return np.column_stack([
            signal.fftconvolve(np_sig[:, 0], hp[:, 0])[:target_len_np],
            signal.fftconvolve(np_sig[:, 0], hp[:, 1])[:target_len_np],
        ])

    y_np = render_noise(sim_brirs)
    ref_np_path = ref_dir / f"noise_{scene_id}.wav"
    ref_np = sf.read(ref_np_path, always_2d=True)[0] if ref_np_path.exists() else render_noise(meas_brirs)
    pk_np = max(float(np.max(np.abs(y_np))), 1e-12)
    sf.write(out_dir / f"noise_{scene_id}_{config}.wav", (0.90 / pk_np) * y_np, np_fs, subtype="FLOAT")

    bark_sim_np = bark_spectrum_db(y_np, np_fs)
    bark_ref_np = bark_spectrum_db(ref_np, np_fs)
    bark_rms_np = float(np.sqrt(np.mean((bark_sim_np - bark_ref_np) ** 2)))
    stft_err_np = multi_res_stft_distance_db(y_np, ref_np, np_fs)

    return {
        "string_bark_rms_db": round(bark_rms_sq, 3),
        "string_mrstft_db": round(stft_err_sq, 3),
        "noise_bark_rms_db": round(bark_rms_np, 3),
        "noise_mrstft_db": round(stft_err_np, 3),
    }


# ---------------------------------------------------------------------------
# Plotting & Reporting
# ---------------------------------------------------------------------------

def plot_binaural(scene_id: str, meas_stats: dict, sim_by_cfg: dict, path: Path) -> None:
    fig, axes = plt.subplots(2, 2, figsize=(12, 7.6), layout="constrained")
    colors = {"default": "#257de0", "hq": "#f47230"}
    bands = np.array(OCTAVE_BANDS_HZ)
    avail_sources = sorted({s for s, _ in meas_stats})
    primary_src = "LS7" if "LS7" in avail_sources else avail_sources[-1]

    # Panel 1: ITD vs HATO yaw for primary source
    ax = axes[0, 0]
    hatos = list(HATO_ANGLES_DEG)
    ax.plot(hatos, [meas_stats[(primary_src, h)]["itd_ms"] for h in hatos], color="#191919",
            linewidth=2, marker="o", label="Measured (FABIAN)")
    for cfg, st in sim_by_cfg.items():
        ax.plot(hatos, [st[(primary_src, h)]["itd_ms"] for h in hatos], color=colors[cfg],
                linewidth=2, marker="o", label=f"Seiche {cfg}")
    ax.set_title(f"Direct-sound ITD vs head yaw ({primary_src}, ms)", loc="left", fontsize=11)
    ax.set_xlabel("Head orientation HATO (°)")
    ax.grid(True, color="#e5e5e5")

    # Panel 2: Early ILD at HATO = +44 deg across octave bands
    ax = axes[0, 1]
    ax.plot(bands, meas_stats[(primary_src, 44)]["ild_db"], color="#191919", linewidth=2, marker="o", label="Measured")
    for cfg, st in sim_by_cfg.items():
        ax.plot(bands, st[(primary_src, 44)]["ild_db"], color=colors[cfg], linewidth=2, marker="o", label=f"Seiche {cfg}")
    ax.set_xscale("log")
    ax.set_xticks(bands, [f"{b}" if b < 1000 else f"{b//1000}k" for b in bands])
    ax.minorticks_off()
    ax.set_title(f"Early ILD at HATO +44° ({primary_src}, dB)", loc="left", fontsize=11)
    ax.grid(True, color="#e5e5e5")

    # Panel 3: Mean late zero-lag interaural coherence across octave bands
    ax = axes[1, 0]
    m_coh = np.mean([v["coherence_late"] for v in meas_stats.values()], axis=0)
    ax.plot(bands, m_coh, color="#191919", linewidth=2, marker="o", label="Measured")
    for cfg, st in sim_by_cfg.items():
        s_coh = np.mean([v["coherence_late"] for v in st.values()], axis=0)
        ax.plot(bands, s_coh, color=colors[cfg], linewidth=2, marker="o", label=f"Seiche {cfg}")
    ax.set_xscale("log")
    ax.set_xticks(bands, [f"{b}" if b < 1000 else f"{b//1000}k" for b in bands])
    ax.minorticks_off()
    ax.set_ylim(-0.3, 1.05)
    ax.set_title("Diffuse late interaural coherence γ₀(f)", loc="left", fontsize=11)
    ax.set_xlabel("Octave band (Hz)")
    ax.grid(True, color="#e5e5e5")

    # Panel 4: Mean IACC_late (80-750 ms) across octave bands
    ax = axes[1, 1]
    m_iacc = np.mean([v["iacc_late"] for v in meas_stats.values()], axis=0)
    ax.plot(bands, m_iacc, color="#191919", linewidth=2, marker="o", label="Measured")
    for cfg, st in sim_by_cfg.items():
        s_iacc = np.mean([v["iacc_late"] for v in st.values()], axis=0)
        ax.plot(bands, s_iacc, color=colors[cfg], linewidth=2, marker="o", label=f"Seiche {cfg}")
    ax.set_xscale("log")
    ax.set_xticks(bands, [f"{b}" if b < 1000 else f"{b//1000}k" for b in bands])
    ax.minorticks_off()
    ax.set_ylim(0.0, 1.05)
    ax.set_title("Late IACC (80–750 ms, LEV)", loc="left", fontsize=11)
    ax.set_xlabel("Octave band (Hz)")
    ax.grid(True, color="#e5e5e5")

    fig.suptitle(f"{SCENES[scene_id].name}: binaural BRIR validation ({len(meas_stats)} source × yaw pairs)",
                 x=0.01, ha="left", fontsize=12)
    handles, labels = axes[0, 0].get_legend_handles_labels()
    fig.legend(handles, labels, loc="outside lower center", ncol=3, frameon=False, fontsize=9)
    fig.savefig(path, dpi=130)
    plt.close(fig)


def git_description() -> str:
    commit = subprocess.run(["git", "rev-parse", "--short", "HEAD"], cwd=REPO_DIR,
                            capture_output=True, text=True).stdout.strip()
    dirty = subprocess.run(["git", "status", "--porcelain", "--", "src"], cwd=REPO_DIR,
                           capture_output=True, text=True).stdout.strip()
    return f"{commit}{' + uncommitted src changes' if dirty else ''}"


def run_scene(scene_id: str, rerun: bool) -> dict:
    scene = SCENES[scene_id]
    meta = read_measured_brirs(scene_id)
    room_path = prepare_binaural_room_file(scene_id, meta)
    meas_stats = analyse_brir_set(meta["brirs"], meta["fs"], meta["listener_pos"],
                                  meta["sources"], scene.temperature_c, measured=True)

    sim_by_cfg = {}
    aur_by_cfg = {}
    runtimes = {}
    parity = None
    for cfg in CONFIGS:
        run_dir, secs, parity = render_binaural(scene_id, room_path, cfg, rerun)
        runtimes[cfg] = secs
        sim_brirs, sim_fs = read_simulated_brirs(scene_id, run_dir, list(meta["sources"]))
        sim_by_cfg[cfg] = analyse_brir_set(sim_brirs, sim_fs, meta["listener_pos"],
                                           meta["sources"], scene.temperature_c)
        aur_by_cfg[cfg] = evaluate_auralizations(scene_id, sim_brirs, meta["brirs"], sim_fs, cfg)

    REPORTS_DIR.mkdir(parents=True, exist_ok=True)
    plot_binaural(scene_id, meas_stats, sim_by_cfg, REPORTS_DIR / f"{scene_id}-binaural.png")

    keys = sorted(meas_stats.keys())
    spec_bands = [str(b) for b in metrics.FULL_SPECTRUM_BANDS_HZ]
    m_spec = np.mean([[meas_stats[k]["spectrum_rel_1k_db"][b] for b in spec_bands] for k in keys], axis=0)
    m_coh = np.mean([meas_stats[k]["coherence_late"] for k in keys], axis=0)
    m_iacce = np.mean([meas_stats[k]["iacc_early"] for k in keys], axis=0)
    m_iaccl = np.mean([meas_stats[k]["iacc_late"] for k in keys], axis=0)

    summary = {}
    for cfg, st in sim_by_cfg.items():
        itd_errs = [st[k]["itd_ms"] - meas_stats[k]["itd_ms"] for k in keys]
        ild_errs = [st[k]["ild_db"] - meas_stats[k]["ild_db"] for k in keys]
        s_coh = np.mean([st[k]["coherence_late"] for k in keys], axis=0)
        s_iacce = np.mean([st[k]["iacc_early"] for k in keys], axis=0)
        s_iaccl = np.mean([st[k]["iacc_late"] for k in keys], axis=0)
        s_spec = np.mean([[st[k]["spectrum_rel_1k_db"][b] for b in spec_bands] for k in keys], axis=0)

        summary[cfg] = {
            "runtime_s": None if runtimes[cfg] is None else round(runtimes[cfg], 2),
            "itd_rmse_ms": round(float(np.sqrt(np.mean(np.square(itd_errs)))), 3),
            "ild_rmse_db": round(float(np.sqrt(np.mean(np.square(ild_errs)))), 2),
            "iacc_early_mae": round(float(np.mean(np.abs(s_iacce - m_iacce))), 3),
            "iacc_late_mae": round(float(np.mean(np.abs(s_iaccl - m_iaccl))), 3),
            "coherence_late_lowfreq_mae": round(float(np.mean(np.abs(s_coh[:2] - m_coh[:2]))), 3),
            "coherence_late_by_band": [round(float(x), 3) for x in s_coh],
            "measured_coherence_late_by_band": [round(float(x), 3) for x in m_coh],
            "spectral_rms_63_16k_db": round(float(np.sqrt(np.mean((s_spec - m_spec) ** 2))), 2),
            **aur_by_cfg[cfg],
        }

    avail_sources = sorted(meta["sources"])
    primary_src = "LS7" if "LS7" in avail_sources else avail_sources[-1]
    lines = [
        f"# Tier 3 Binaural & Auralization Validation: BRAS {scene.name}",
        "",
        f"Generated {datetime.date.today().isoformat()} from Seiche `{git_description()}`.",
        f"Measured data: {BRAS_CITATION} (`{scene_id}_BRIRs.sofa`, FABIAN dummy head across "
        f"{len(HATO_ANGLES_DEG)} head yaw angles `{list(HATO_ANGLES_DEG)}°` × {len(avail_sources)} sources `{avail_sources}`).",
        f"Physics parity verified: `{' '.join([*COMMON_FLAGS, *cli_climate_flags(scene_id)])}`, "
        f"{parity['triangles_verified']} triangles / {parity['surfaces_verified']} surfaces / "
        f"{parity['materials_verified']} materials matched 100%.",
        "",
        "> Note: BRAS BRIRs use directional Genelec 8020c studio monitors aimed at MP6, whereas Seiche "
        "models omnidirectional point sources; direct-sound ITD, head-yaw ILD slope, and diffuse late "
        "interaural coherence (`IACC_late`, `γ₀(f)`) directly reflect head & room physics.",
        "",
        "## Binaural & Perceptual Scorecard",
        "",
        "| Config | Render time | ITD RMSE (ms) | Early ILD RMSE (dB) | IACC_early MAE | IACC_late MAE | Low-freq Coh. MAE (125–250 Hz) | Spec. RMS 63–16k (dB) | String Quartet Bark RMS (dB) | String MR-STFT (dB) | Noise Bark RMS (dB) |",
        "|---|---|---|---|---|---|---|---|---|---|---|",
    ]
    for cfg, s in summary.items():
        rt = "cached" if s["runtime_s"] is None else f"{s['runtime_s']:.1f} s"
        lines.append(
            f"| {cfg} | {rt} | {s['itd_rmse_ms']:.3f} | {s['ild_rmse_db']:.2f} | {s['iacc_early_mae']:.3f} | "
            f"{s['iacc_late_mae']:.3f} | {s['coherence_late_lowfreq_mae']:.3f} | {s['spectral_rms_63_16k_db']:.2f} | "
            f"{s['string_bark_rms_db']:.2f} | {s['string_mrstft_db']:.2f} | {s['noise_bark_rms_db']:.2f} |"
        )

    lines += [
        "",
        "## Diffuse Late Interaural Coherence `γ₀(f)` (80–750 ms)",
        "",
        "| Source | " + " | ".join(f"{b} Hz" for b in OCTAVE_BANDS_HZ) + " |",
        "|---|" + "---|" * len(OCTAVE_BANDS_HZ),
        "| Measured (FABIAN) | " + " | ".join(f"{v:+.2f}" for v in m_coh) + " |",
    ]
    for cfg, s in summary.items():
        lines.append(f"| Seiche {cfg} | " + " | ".join(f"{v:+.2f}" for v in s["coherence_late_by_band"]) + " |")

    lines += [
        "",
        f"## Direct-Sound ITD Sweep on `{primary_src}` (ms)",
        "",
        "| Source | " + " | ".join(f"{h:+d}°" for h in HATO_ANGLES_DEG) + " |",
        "|---|" + "---|" * len(HATO_ANGLES_DEG),
        "| Measured (FABIAN) | " + " | ".join(f"{meas_stats[(primary_src, h)]['itd_ms']:+.3f}" for h in HATO_ANGLES_DEG) + " |",
    ]
    for cfg, st in sim_by_cfg.items():
        lines.append(f"| Seiche {cfg} | " + " | ".join(f"{st[(primary_src, h)]['itd_ms']:+.3f}" for h in HATO_ANGLES_DEG) + " |")

    lines += ["", "## Figures", "", f"![Binaural validation]({scene_id}-binaural.png)", ""]
    (REPORTS_DIR / f"{scene_id}-binaural.md").write_text("\n".join(lines), encoding="utf-8")

    payload = {
        "scene": scene_id, "seiche": git_description(),
        "flags": [*COMMON_FLAGS, *cli_climate_flags(scene_id)],
        "physics_parity": parity,
        "hato_angles_deg": list(HATO_ANGLES_DEG), "summary": summary,
    }
    (REPORTS_DIR / f"{scene_id}-binaural.json").write_text(json.dumps(payload, indent=2) + "\n", encoding="utf-8")

    print(f"{scene_id} binaural: report written to {REPORTS_DIR / f'{scene_id}-binaural.md'}")
    for cfg, s in summary.items():
        print(f"  {cfg:8s} ITD_RMSE={s['itd_rmse_ms']:.3f}ms  ILD_RMSE={s['ild_rmse_db']:.2f}dB  "
              f"LowFreqCoh_MAE={s['coherence_late_lowfreq_mae']:.3f}  StringBark={s['string_bark_rms_db']:.2f}dB  "
              f"StringSTFT={s['string_mrstft_db']:.2f}dB")
    return payload


def write_tier3_summary(all_payloads: dict[str, dict]) -> None:
    scene_list = ", ".join(sorted(all_payloads))
    lines = [
        f"# Tier 3: BRAS Binaural BRIR & Perceptual Auralization Summary ({scene_list})",
        "",
        f"Generated {datetime.date.today().isoformat()} from Seiche `{git_description()}`.",
        "",
        "| Scene | Config | ITD RMSE (ms) | Early ILD RMSE (dB) | IACC_early MAE | IACC_late MAE | Low-freq Coh. MAE | Spec. RMS 63–16k (dB) | String Bark RMS (dB) | String MR-STFT (dB) | Noise Bark RMS (dB) |",
        "|---|---|---|---|---|---|---|---|---|---|---|",
    ]
    for sid, p in all_payloads.items():
        for cfg in ("default", "hq"):
            s = p["summary"][cfg]
            lines.append(
                f"| {sid} | {cfg} | {s['itd_rmse_ms']:.3f} | {s['ild_rmse_db']:.2f} | {s['iacc_early_mae']:.3f} | "
                f"{s['iacc_late_mae']:.3f} | {s['coherence_late_lowfreq_mae']:.3f} | {s['spectral_rms_63_16k_db']:.2f} | "
                f"{s['string_bark_rms_db']:.2f} | {s['string_mrstft_db']:.2f} | {s['noise_bark_rms_db']:.2f} |"
            )
    (REPORTS_DIR / "tier3-summary.md").write_text("\n".join(lines) + "\n", encoding="utf-8")
    (REPORTS_DIR / "tier3-summary.json").write_text(
        json.dumps({"seiche": git_description(), "scenes": {k: v["summary"] for k, v in all_payloads.items()}}, indent=2) + "\n",
        encoding="utf-8",
    )
    print(f"Tier 3 summary written to {REPORTS_DIR / 'tier3-summary.md'}")


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--scene", required=True, choices=[*sorted(SCENES), "all"])
    parser.add_argument("--rerun", action="store_true", help="re-render runs that already exist")
    args = parser.parse_args()
    if args.scene == "all":
        all_p = {sid: run_scene(sid, args.rerun) for sid in sorted(SCENES)}
        write_tier3_summary(all_p)
    else:
        run_scene(args.scene, args.rerun)


if __name__ == "__main__":
    main()
