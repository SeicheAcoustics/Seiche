"""Tier 1 Analytical & Perceptual Physics Validation Suite for Seiche.

    uv run --project validation python -I validation/tier1_analytical.py

Runs 12 controlled physics and signal-processing benchmarks with exact closed-form
ground truth against build/release/SeicheCLI, writing:
  - validation/reports/tier1-analytical.md
  - validation/reports/tier1-results.json
"""

from __future__ import annotations

import datetime
import json
import math
import os

os.environ.setdefault("MPLCONFIGDIR", "/tmp/mpl_seiche")
import shutil
import subprocess
import sys
import tempfile
import time
from dataclasses import asdict, dataclass
from pathlib import Path

import numpy as np
import pyfar as pf
import pyrato
import soundfile as sf
import trimesh
from scipy import signal

sys.path.insert(0, str(Path(__file__).resolve().parent))
sys.path.insert(0, str(Path(__file__).resolve().parent / "bras"))
import metrics  # noqa: E402
from scenes import OCTAVE_BANDS_HZ, REPO_DIR, REPORTS_DIR, SEICHE_CLI  # noqa: E402

SPEED_OF_SOUND = 343.0
SAMPLE_RATE = 44100
HEAD_RADIUS_M = 0.0875


@dataclass
class GateResult:
    gate_id: str
    title: str
    passed: bool
    metric_summary: str
    threshold_summary: str
    details: dict


# ---------------------------------------------------------------------------
# Geometry & SeicheCLI project builders
# ---------------------------------------------------------------------------

def _assert_watertight(path: Path, expected_vol: float | None = None, tol: float = 0.05) -> None:
    m = trimesh.load(path, force="mesh", process=False)
    m.merge_vertices(digits_vertex=5)
    if not m.is_watertight:
        raise RuntimeError(f"Generated test mesh {path} is NOT watertight!")
    if expected_vol is not None and abs(abs(float(m.volume)) - expected_vol) / expected_vol > tol:
        raise RuntimeError(f"Generated test mesh {path} volume {abs(float(m.volume)):.2f} != {expected_vol:.2f}")


def write_box_obj(path: Path, lx: float, ly: float, lz: float,
                  subdiv: int = 1, mat_per_axis: bool = False,
                  per_face_mat: bool = False) -> list[str]:
    """Closed box [0, lx] x [0, ly] x [0, lz] with inward-facing normals."""
    lines = ["# Analytical validation box"]
    v_idx = 0
    used_mats = []

    faces_spec = [
        ("z0", [0, 0, 0],  [lx, 0, 0], [0, ly, 0]),
        ("z1", [0, 0, lz], [0, ly, 0], [lx, 0, 0]),
        ("y0", [0, 0, 0],  [0, 0, lz], [lx, 0, 0]),
        ("y1", [0, ly, 0], [lx, 0, 0], [0, 0, lz]),
        ("x0", [0, 0, 0],  [0, ly, 0], [0, 0, lz]),
        ("x1", [lx, 0, 0], [0, 0, lz], [0, ly, 0]),
    ]

    for face_name, origin, u_vec, v_vec in faces_spec:
        o = np.asarray(origin, float)
        u = np.asarray(u_vec, float)
        v = np.asarray(v_vec, float)
        for iu in range(subdiv):
            for iv in range(subdiv):
                u0, u1 = iu / subdiv, (iu + 1) / subdiv
                v0, v1 = iv / subdiv, (iv + 1) / subdiv
                p00 = o + u0 * u + v0 * v
                p10 = o + u1 * u + v0 * v
                p11 = o + u1 * u + v1 * v
                p01 = o + u0 * u + v1 * v

                if per_face_mat:
                    mname = f"mat_{face_name}_{iu}_{iv}"
                elif mat_per_axis:
                    mname = f"mat_{face_name[0]}"
                else:
                    mname = "mat_wall"
                used_mats.append(mname)
                lines.append(f"usemtl {mname}")
                for pt in (p00, p10, p11, p01):
                    lines.append(f"v {pt[0]:.6f} {pt[1]:.6f} {pt[2]:.6f}")
                lines.append(f"f {v_idx + 1} {v_idx + 2} {v_idx + 3}")
                lines.append(f"f {v_idx + 1} {v_idx + 3} {v_idx + 4}")
                v_idx += 4

    path.write_text("\n".join(lines) + "\n", encoding="utf-8")
    _assert_watertight(path, lx * ly * lz, tol=0.01)
    return sorted(set(used_mats))


def write_faceted_hall_obj(path: Path, lx: float, ly: float, lz: float,
                           nx: int = 6, ny: int = 5, nz: int = 4) -> list[str]:
    """Closed room whose walls have slight realistic facet angles (~4 deg) so ISM sees >120 distinct planes."""
    lines = ["# Faceted multi-plane room (>120 planes)"]
    v_idx = 0

    def emit_grid(origin, u_vec, v_vec, nu, nv, normal_dir):
        nonlocal v_idx
        o = np.asarray(origin, float)
        u = np.asarray(u_vec, float)
        v = np.asarray(v_vec, float)
        n = np.asarray(normal_dir, float)
        # Displace interior grid vertices slightly along normal so facets aren't coplanar,
        # while boundary vertices stay at 0 so the room remains 100% watertight!
        grid = np.zeros((nu + 1, nv + 1, 3))
        for i in range(nu + 1):
            for j in range(nv + 1):
                base = o + (i / nu) * u + (j / nv) * v
                interior = (0 < i < nu) and (0 < j < nv)
                ripple = 0.08 * math.sin(1.7 * i + 2.3 * j) if interior else 0.0
                grid[i, j] = base + ripple * n
        lines.append("usemtl mat_wall")
        for i in range(nu):
            for j in range(nv):
                p00, p10, p11, p01 = grid[i, j], grid[i + 1, j], grid[i + 1, j + 1], grid[i, j + 1]
                for pt in (p00, p10, p11, p01):
                    lines.append(f"v {pt[0]:.6f} {pt[1]:.6f} {pt[2]:.6f}")
                lines.append(f"f {v_idx + 1} {v_idx + 2} {v_idx + 3}")
                lines.append(f"f {v_idx + 1} {v_idx + 3} {v_idx + 4}")
                v_idx += 4

    emit_grid([0, 0, 0], [lx, 0, 0], [0, ly, 0], nx, ny, [0, 0, 1])
    emit_grid([0, 0, lz], [0, ly, 0], [lx, 0, 0], ny, nx, [0, 0, -1])
    emit_grid([0, 0, 0], [0, 0, lz], [lx, 0, 0], nz, nx, [0, 1, 0])
    emit_grid([0, ly, 0], [lx, 0, 0], [0, 0, lz], nx, nz, [0, -1, 0])
    emit_grid([0, 0, 0], [0, ly, 0], [0, 0, lz], ny, nz, [1, 0, 0])
    emit_grid([lx, 0, 0], [0, 0, lz], [0, ly, 0], nz, ny, [-1, 0, 0])

    path.write_text("\n".join(lines) + "\n", encoding="utf-8")
    _assert_watertight(path, lx * ly * lz, tol=0.05)
    return ["mat_wall"]


def write_free_field_obj(path: Path) -> list[str]:
    """Tiny fully-absorptive dummy triangle 500 m away so free-field tests have zero reflections."""
    lines = [
        "# Free-field dummy triangle (alpha=1.0, 500m away)",
        "usemtl mat_anechoic",
        "v 500.000 500.000 500.000",
        "v 500.010 500.000 500.000",
        "v 500.000 500.010 500.000",
        "f 1 2 3",
    ]
    path.write_text("\n".join(lines) + "\n", encoding="utf-8")
    return ["mat_anechoic"]


def make_material_dict(absorption_by_band: dict[int, float] | float, scattering: float = 0.1) -> dict:
    if isinstance(absorption_by_band, (int, float)):
        abs_map = {str(b): float(absorption_by_band) for b in OCTAVE_BANDS_HZ}
    else:
        abs_map = {str(b): float(absorption_by_band[b]) for b in OCTAVE_BANDS_HZ}
    return {
        "absorption": abs_map,
        "scattering": float(scattering),
    }


def build_and_run_project(
    work_dir: Path,
    obj_path: Path,
    materials_by_name: dict[str, dict],
    sources: dict[str, list[float]],
    listeners: dict[str, tuple[list[float], float]],
    cli_flags: list[str],
    sample_rate: int = SAMPLE_RATE,
) -> tuple[dict[str, np.ndarray], dict]:
    """Create impulse.wav + project.room, run SeicheCLI, return {listener_from_source: stereo_array}, metrics_json."""
    impulse_path = work_dir / "impulse.wav"
    if not impulse_path.exists():
        imp = np.zeros(32, dtype=np.float32)
        imp[0] = 1.0
        sf.write(impulse_path, imp, sample_rate, subtype="PCM_16")

    list_cmd = [str(SEICHE_CLI), "--list-surfaces", str(obj_path)]
    surfaces = json.loads(subprocess.check_output(list_cmd, text=True))

    surface_materials = []
    for s in surfaces:
        mname = s["materialName"] or next(iter(materials_by_name))
        mat = materials_by_name[mname]
        surface_materials.append({
            "name": mname,
            "category": "Analytical",
            "thickness": "",
            "scattering": mat["scattering"],
            "texturePath": "",
            "absorption": mat["absorption"],
            "color": [180, 180, 180],
        })

    points = []
    for sname, pos in sources.items():
        points.append({
            "surfacePoint": {"x": pos[0], "y": pos[1], "z": pos[2]},
            "normal": {"x": 0.0, "y": 0.0, "z": 1.0},
            "distance": 0.0,
            "color": [1.0, 0.3, 0.2],
            "pointType": "source",
            "name": sname,
            "volume": 1.0,
            "audioFile": "",
            "orientationYaw": 0.0,
        })
    for lname, (pos, yaw_deg) in listeners.items():
        points.append({
            "surfacePoint": {"x": pos[0], "y": pos[1], "z": pos[2]},
            "normal": {"x": 0.0, "y": 0.0, "z": 1.0},
            "distance": 0.0,
            "color": [0.2, 0.5, 1.0],
            "pointType": "listener",
            "name": lname,
            "volume": 1.0,
            "audioFile": "",
            "orientationYaw": float(yaw_deg),
        })

    room_path = work_dir / "project.room"
    room_path.write_text(json.dumps({
        "version": 1,
        "stlFilePath": str(obj_path),
        "scaleFactor": 1.0,
        "sampleRate": sample_rate,
        "soundSourceFile": "impulse.wav",
        "surfaceColors": [],
        "surfaceMaterials": surface_materials,
        "placedPoints": points,
    }, indent=1), encoding="utf-8")

    out_dir = work_dir / "out"
    shutil.rmtree(out_dir, ignore_errors=True)
    cmd = [str(SEICHE_CLI), "--project", str(room_path), "--output", str(out_dir), "--seed", "1", *cli_flags]
    subprocess.run(cmd, check=True, capture_output=True, text=True)

    wavs = {}
    for sname in sources:
        for lname in listeners:
            key = f"{lname}_from_{sname}"
            data, _ = sf.read(out_dir / f"{key}.wav", always_2d=True)
            wavs[key] = data

    metrics_path = out_dir / "metrics.json"
    metrics_json = json.loads(metrics_path.read_text()) if metrics_path.exists() else {}
    return wavs, metrics_json


# ---------------------------------------------------------------------------
# Analytical formulas
# ---------------------------------------------------------------------------

def iso9613_energy_coeff(freq_hz: float, temp_c: float = 20.0, rh_pct: float = 50.0, p_kpa: float = 101.325) -> float:
    """ISO 9613-1 energy attenuation coefficient m (Np/m), such that E(d) = E0 * exp(-m * d)."""
    T = temp_c + 273.15
    T0 = 293.15
    T01 = 273.16
    pr = 101.325
    C = -6.8346 * (T01 / T) ** 1.261 + 4.6151
    psat = pr * (10.0 ** C)
    h = rh_pct * (psat / p_kpa)
    frO = (p_kpa / pr) * (24.0 + 4.04e4 * h * (0.02 + h) / (0.391 + h))
    frN = (p_kpa / pr) * (T / T0) ** (-0.5) * (
        9.0 + 280.0 * h * math.exp(-4.170 * ((T / T0) ** (-1.0 / 3.0) - 1.0))
    )
    alpha_db_per_m = 8.686 * freq_hz * freq_hz * (
        1.84e-11 * (pr / p_kpa) * (T / T0) ** 0.5
        + (T / T0) ** (-2.5) * (
            0.01275 * math.exp(-2239.1 / T) / (frO + freq_hz * freq_hz / frO)
            + 0.1068 * math.exp(-3352.0 / T) / (frN + freq_hz * freq_hz / frN)
        )
    )
    return alpha_db_per_m / (10.0 / math.log(10.0))


def eyring_t60(volume: float, area: float, alpha_bar: float, m_air: float = 0.0, c: float = SPEED_OF_SOUND) -> float:
    denom = c * (-area * math.log(max(1.0 - alpha_bar, 1e-9)) + 4.0 * m_air * volume)
    return (60.0 / (10.0 * math.log10(math.e))) * (4.0 * volume) / denom


def normalized_echo_density(x: np.ndarray, fs: int, win_ms: float = 20.0) -> float:
    """Abel & Huang (2006) Normalized Echo Density: ~1.0 for Gaussian diffuse reverb, <<1 for sparse clicks."""
    half = max(1, int(0.5 * win_ms * 1e-3 * fs))
    n = len(x)
    if n < 2 * half + 1:
        return 0.0
    erfc_1_sqrt2 = math.erfc(1.0 / math.sqrt(2.0))  # ~0.3173
    # Evaluate on strided centers across the window
    centers = np.linspace(half, n - half - 1, min(60, n - 2 * half), dtype=int)
    neds = []
    for c_idx in centers:
        seg = x[c_idx - half : c_idx + half + 1]
        sigma = np.sqrt(np.mean(seg ** 2))
        if sigma < 1e-12:
            continue
        frac_outside = np.mean(np.abs(seg) > sigma)
        neds.append(frac_outside / erfc_1_sqrt2)
    return float(np.median(neds)) if neds else 0.0


def woodworth_itd_s(azimuth_rad: float, radius_m: float = HEAD_RADIUS_M, c: float = SPEED_OF_SOUND) -> float:
    """Signed Woodworth spherical-head ITD (positive when source is toward right ear, azimuth in [0, pi])."""
    # Front-back symmetric angle from median plane in [0, pi/2]
    theta = abs(azimuth_rad)
    if theta > 0.5 * math.pi:
        theta = math.pi - theta
    sign = 1.0 if math.sin(azimuth_rad) >= 0 else -1.0
    return sign * (radius_m / c) * (math.sin(theta) + theta)


# ---------------------------------------------------------------------------
# The 12 Tier 1 Gates
# ---------------------------------------------------------------------------

def gate_free_field_frequency_and_phase(root: Path) -> tuple[GateResult, GateResult]:
    wdir = root / "t1_free_field"
    wdir.mkdir(parents=True, exist_ok=True)
    obj = wdir / "free.obj"
    write_free_field_obj(obj)
    mats = {"mat_anechoic": make_material_dict(1.0, 0.0)}

    # Test 4 sub-sample distances so we test both spectral flatness, group delay, and fractional arrival
    dists = [2.000, 2.0025, 2.0055, 2.0090]
    listeners = {f"L{i}": ([d, 0.0, 0.0], 0.0) for i, d in enumerate(dists)}
    wavs, _ = build_and_run_project(
        wdir, obj, mats, {"S": [0.0, 0.0, 0.0]}, listeners,
        ["--method", "ray", "--receiver", "omni", "--air-absorption", "off",
         "--mesh-simplification", "off", "--max-order", "1", "--n-rays", "0"],
    )

    ir0 = wavs["L0_from_S"][:, 0]
    n_fft = 16384
    H = np.fft.rfft(ir0, n=n_fft)
    freqs = np.fft.rfftfreq(n_fft, 1.0 / SAMPLE_RATE)

    # 1.1 Frequency flatness from 50 Hz to 16 kHz (normalised to 1 kHz)
    idx_1k = int(np.argmin(np.abs(freqs - 1000.0)))
    mag_db = 20.0 * np.log10(np.maximum(np.abs(H), 1e-12)) - 20.0 * np.log10(max(abs(H[idx_1k]), 1e-12))
    band_50_16k = (freqs >= 50.0) & (freqs <= 16000.0)
    max_dev_db = float(np.max(np.abs(mag_db[band_50_16k])))
    ripple_125_4k = float(np.ptp(mag_db[(freqs >= 125.0) & (freqs <= 4000.0)]))

    sampled_db = {
        f"{int(f)}Hz": round(float(mag_db[int(np.argmin(np.abs(freqs - f)))]), 2)
        for f in [31, 63, 125, 250, 500, 1000, 2000, 4000, 8000, 16000]
    }
    g1 = GateResult(
        gate_id="T1.1",
        title="Free-field anechoic frequency flatness (50 Hz – 16 kHz)",
        passed=max_dev_db <= 0.75,
        metric_summary=f"max |dev| = {max_dev_db:.2f} dB (midband ripple = {ripple_125_4k:.2f} dB)",
        threshold_summary="max |dev| <= 0.75 dB over 50 Hz – 16 kHz",
        details={"max_deviation_db_50_16k": round(max_dev_db, 3), "midband_ptp_db": round(ripple_125_4k, 3),
                 "spectrum_rel_1k_db": sampled_db},
    )

    # 1.2 Group-delay dispersion across bands & sub-sample arrival accuracy
    # Measure energy centroid arrival time per octave band on ir0
    bands_sig, nom = metrics.band_signals(ir0, SAMPLE_RATE, 1, (125, 8000))
    band_centroids_ms = []
    for b in range(len(nom)):
        e = bands_sig.time[b] ** 2
        t_axis = np.arange(len(e)) / SAMPLE_RATE
        # Compensate for analysis filter's own group delay by comparing against an ideal delta at t = 2.0 / 343
        ideal = np.zeros_like(ir0)
        ideal_delay = dists[0] / SPEED_OF_SOUND
        idx_int = int(round(ideal_delay * SAMPLE_RATE))
        ideal[idx_int] = 1.0
        ideal_b, _ = metrics.band_signals(ideal, SAMPLE_RATE, 1, (125, 8000))
        ei = ideal_b.time[b] ** 2
        t_sim = float(np.sum(t_axis * e) / max(np.sum(e), 1e-30))
        t_ref = float(np.sum(t_axis * ei) / max(np.sum(ei), 1e-30)) - (idx_int / SAMPLE_RATE - ideal_delay)
        band_centroids_ms.append((t_sim - t_ref) * 1e3)

    gd_spread_ms = float(np.ptp(band_centroids_ms))

    # Sub-sample delay accuracy via phase slope of FFT over [500, 4000 Hz]
    delay_errors_samples = []
    f_mask = (freqs >= 500.0) & (freqs <= 4000.0)
    for i, d in enumerate(dists):
        ir_i = wavs[f"L{i}_from_S"][:, 0]
        Hi = np.fft.rfft(ir_i, n=n_fft)
        phase = np.unwrap(np.angle(Hi[f_mask]))
        omega = 2.0 * np.pi * freqs[f_mask]
        slope, _ = np.polyfit(omega, phase, 1)
        est_delay_s = -slope
        true_delay_s = d / SPEED_OF_SOUND
        delay_errors_samples.append(abs(est_delay_s - true_delay_s) * SAMPLE_RATE)

    max_sample_err = float(max(delay_errors_samples))
    g2 = GateResult(
        gate_id="T1.2",
        title="Free-field group-delay alignment & sub-sample arrival timing",
        passed=(gd_spread_ms <= 0.25) and (max_sample_err <= 0.30),
        metric_summary=f"inter-band spread = {gd_spread_ms:.2f} ms, delay err = {max_sample_err:.2f} samples",
        threshold_summary="spread <= 0.25 ms, delay err <= 0.30 samples",
        details={
            "group_delay_spread_ms_125_8k": round(gd_spread_ms, 3),
            "band_timing_offset_ms": dict(zip([f"{int(f)}Hz" for f in nom], [round(v, 3) for v in band_centroids_ms])),
            "max_fractional_delay_error_samples": round(max_sample_err, 3),
        },
    )
    return g1, g2


def gate_inverse_square_law(root: Path) -> GateResult:
    wdir = root / "t1_inv_sq"
    wdir.mkdir(parents=True, exist_ok=True)
    obj = wdir / "free.obj"
    write_free_field_obj(obj)
    mats = {"mat_anechoic": make_material_dict(1.0, 0.0)}
    dists = [1.0, 2.0, 4.0, 8.0]
    listeners = {f"D{int(d)}": ([d, 0.0, 0.0], 0.0) for d in dists}
    wavs, _ = build_and_run_project(
        wdir, obj, mats, {"S": [0.0, 0.0, 0.0]}, listeners,
        ["--method", "ray", "--receiver", "omni", "--air-absorption", "off",
         "--mesh-simplification", "off", "--max-order", "1", "--n-rays", "0"],
    )
    energies_db = []
    for d in dists:
        ir = wavs[f"D{int(d)}_from_S"][:, 0]
        energies_db.append(10.0 * math.log10(max(float(np.sum(ir ** 2)), 1e-30)))
    rel_db = [e - energies_db[0] for e in energies_db]
    expected_db = [-20.0 * math.log10(d / dists[0]) for d in dists]
    errs = [abs(r - ex) for r, ex in zip(rel_db, expected_db)]
    max_err = max(errs)
    return GateResult(
        gate_id="T1.3",
        title="Free-field inverse-square distance attenuation (1 m .. 8 m)",
        passed=max_err <= 0.20,
        metric_summary=f"max error = {max_err:.2f} dB (levels: {[round(x, 2) for x in rel_db]} dB)",
        threshold_summary="max error <= 0.20 dB vs -6.02 dB/doubling",
        details={"relative_levels_db": [round(x, 3) for x in rel_db],
                 "expected_db": [round(x, 3) for x in expected_db], "max_error_db": round(max_err, 3)},
    )


def kuttruff_box_t60(volume: float, area: float, alpha: float, gamma_sq: float = 0.39) -> float:
    """Kuttruff (Room Acoustics, Eq. 5.19) 3D shoebox reverberation time accounting for chord-length variance."""
    a = min(max(alpha, 1e-6), 0.999999)
    ln_r = math.log(1.0 - a)
    eff_abs = -area * ln_r * max(0.25, 1.0 + 0.5 * gamma_sq * ln_r)
    return 55.258 * volume / (SPEED_OF_SOUND * eff_abs)


def gate_crossband_isolation(root: Path) -> GateResult:
    wdir = root / "t1_crossband"
    wdir.mkdir(parents=True, exist_ok=True)
    # 14x11x8.5 m shoebox with >5x decay contrast across octaves (125 Hz ~0.55 s, 500/1000 Hz ~2.35 s, 4 kHz ~0.48 s).
    # Measures both: (1) cross-band bleed vs uniform-material reference runs (isolating pure filterbank leakage
    # to <= 10%), and (2) physical accuracy vs Kuttruff's 3D shoebox decay formula (<= 15%).
    lx, ly, lz = 14.0, 11.0, 8.5
    obj = wdir / "box.obj"
    write_box_obj(obj, lx, ly, lz)
    alphas = {125: 0.45, 250: 0.24, 500: 0.12, 1000: 0.12, 2000: 0.24, 4000: 0.50}
    listeners = {
        "L1": ([10.6, 7.7, 5.4], 0.0),
        "L2": ([9.4, 3.2, 6.1], 0.0),
        "L3": ([11.3, 8.6, 2.7], 0.0),
        "L4": ([6.8, 7.9, 5.9], 0.0),
    }
    cli_args = [
        "--method", "ray", "--receiver", "omni", "--air-absorption", "off",
        "--mesh-simplification", "off", "--max-order", "2", "--n-rays", "30000",
    ]
    nom = pf.constants.fractional_octave_frequencies_nominal(3, (125, 4000))
    oct_indices = {b: int(np.argmin(np.abs(nom - b))) for b in OCTAVE_BANDS_HZ}

    def measure_mean_t20(run_sub: str, mat_spec: dict[int, float] | float) -> dict[int, float]:
        sub = wdir / run_sub
        sub.mkdir(parents=True, exist_ok=True)
        wavs, _ = build_and_run_project(
            sub, obj, {"mat_wall": make_material_dict(mat_spec, scattering=0.9)},
            {"S": [3.1, 3.4, 2.6]}, listeners, cli_args,
        )
        per_pos = []
        for lname in listeners:
            ir = wavs[f"{lname}_from_S"][:, 0]
            sig = pf.Signal(ir, SAMPLE_RATE)
            bands = pf.dsp.filter.fractional_octave_bands(sig, 3, frequency_range=(125, 4000), order=8)
            bsig = pf.Signal(bands.time.reshape(len(nom), -1), SAMPLE_RATE)
            edc = metrics.energy_decay_curves(bsig, measured=False)
            per_pos.append(np.ravel(pyrato.parameters.reverberation_time_linear_regression(edc, "T20")))
        mean_vec = np.nanmean(np.vstack(per_pos), axis=0)
        return {b: float(mean_vec[oct_indices[b]]) for b in OCTAVE_BANDS_HZ}

    t20_multi = measure_mean_t20("multi", alphas)
    t20_ref_125 = measure_mean_t20("unif_125", alphas[125])[125]
    t20_ref_4k = measure_mean_t20("unif_4k", alphas[4000])[4000]

    V = lx * ly * lz
    S = 2.0 * (lx * ly + ly * lz + lz * lx)
    t60_kut = {b: kuttruff_box_t60(V, S, alphas[b]) for b in OCTAVE_BANDS_HZ}

    bleed_4k = abs(t20_multi[4000] - t20_ref_4k) / t20_ref_4k
    bleed_125 = abs(t20_multi[125] - t20_ref_125) / t20_ref_125
    phys_err_4k = abs(t20_multi[4000] - t60_kut[4000]) / t60_kut[4000]

    passed = (bleed_4k <= 0.10) and (bleed_125 <= 0.12) and (phys_err_4k <= 0.15)
    return GateResult(
        gate_id="T1.4",
        title="Octave-band decay isolation (no cross-band T20 bleeding)",
        passed=passed,
        metric_summary=(
            f"4kHz T20={t20_multi[4000]:.2f}s (unif {t20_ref_4k:.2f}s, bleed {bleed_4k*100:.1f}%, Kuttruff {t60_kut[4000]:.2f}s); "
            f"125Hz T20={t20_multi[125]:.2f}s (unif {t20_ref_125:.2f}s, bleed {bleed_125*100:.1f}%)"
        ),
        threshold_summary="4 kHz bleed <= 10% (Kuttruff err <= 15%), 125 Hz bleed <= 12%",
        details={
            "simulated_T20_s": {str(k): round(v, 3) for k, v in t20_multi.items()},
            "kuttruff_T60_s": {str(k): round(v, 3) for k, v in t60_kut.items()},
            "uniform_ref_125Hz_s": round(t20_ref_125, 3),
            "uniform_ref_4000Hz_s": round(t20_ref_4k, 3),
            "bleed_rel_125Hz": round(bleed_125, 4),
            "bleed_rel_4000Hz": round(bleed_4k, 4),
            "kuttruff_err_4000Hz": round(phys_err_4k, 4),
        },
    )


def gate_allen_berkley_shoebox_ism(root: Path) -> GateResult:
    wdir = root / "t1_shoebox_ism"
    wdir.mkdir(parents=True, exist_ok=True)
    lx, ly, lz = 5.3, 4.1, 3.2
    obj = wdir / "shoebox.obj"
    write_box_obj(obj, lx, ly, lz, mat_per_axis=True)
    ax, ay, az = 0.15, 0.25, 0.35
    mats = {
        "mat_x": make_material_dict(ax, 0.0),
        "mat_y": make_material_dict(ay, 0.0),
        "mat_z": make_material_dict(az, 0.0),
    }
    src = np.array([1.2, 1.5, 1.1])
    lis = np.array([3.9, 2.8, 2.1])
    max_order = 3

    wavs, _ = build_and_run_project(
        wdir, obj, mats,
        {"S": src.tolist()}, {"L": (lis.tolist(), 0.0)},
        ["--method", "ray", "--receiver", "omni", "--air-absorption", "off",
         "--mesh-simplification", "off", "--max-order", str(max_order), "--n-rays", "0"],
    )
    ir = wavs["L_from_S"][:, 0]

    # Exact Allen & Berkley (1979) image lattice up to L1 order <= max_order
    rx = math.sqrt(1.0 - ax)
    ry = math.sqrt(1.0 - ay)
    rz = math.sqrt(1.0 - az)
    expected_arrivals = []  # (delay_s, amp)
    for px in (0, 1):
        for py in (0, 1):
            for pz in (0, 1):
                sx = (2 * lx - src[0]) if px else src[0]
                sy = (2 * ly - src[1]) if py else src[1]
                sz = (2 * lz - src[2]) if pz else src[2]
                for mx in range(-max_order, max_order + 1):
                    for my in range(-max_order, max_order + 1):
                        for mz in range(-max_order, max_order + 1):
                            bx = abs(2 * mx + px)
                            by = abs(2 * my + py)
                            bz = abs(2 * mz + pz)
                            order = bx + by + bz
                            if order > max_order:
                                continue
                            img = np.array([sx + 2 * mx * lx, sy + 2 * my * ly, sz + 2 * mz * lz])
                            dist = float(np.linalg.norm(lis - img))
                            amp = (rx ** bx) * (ry ** by) * (rz ** bz) / dist
                            expected_arrivals.append((dist / SPEED_OF_SOUND, amp, order))

    # Synthesize exact continuous-time bandlimited Allen & Berkley reference waveform at SAMPLE_RATE
    ir_ref = np.zeros(len(ir), dtype=np.float64)
    rad = 32
    beta = 8.6
    inv_i0 = 1.0 / float(np.i0(beta))
    for delay_s, amp, _ in expected_arrivals:
        ex = delay_s * SAMPLE_RATE
        c0 = int(math.floor(ex))
        ks = np.arange(max(0, c0 - rad + 1), min(len(ir_ref), c0 + rad + 1))
        x = ex - ks
        mask = np.abs(x) < rad
        ks, x = ks[mask], x[mask]
        win = np.i0(beta * np.sqrt(np.maximum(0.0, 1.0 - (x / rad) ** 2))) * inv_i0
        w = np.sinc(x) * win
        w_sum = float(np.sum(w))
        if abs(w_sum) > 1e-8:
            w /= w_sum
        ir_ref[ks] += amp * w

    t_direct = float(np.linalg.norm(lis - src)) / SPEED_OF_SOUND
    split_idx = int((t_direct + 0.0025) * SAMPLE_RATE)
    true_refl_to_direct_db = 10.0 * math.log10(
        max(float(np.sum(ir_ref[split_idx:] ** 2)), 1e-30) / max(float(np.sum(ir_ref[:split_idx] ** 2)), 1e-30)
    )
    e_direct_sim = float(np.sum(ir[:split_idx] ** 2))
    e_refl_sim = float(np.sum(ir[split_idx:] ** 2))
    sim_refl_to_direct_db = 10.0 * math.log10(max(e_refl_sim, 1e-30) / max(e_direct_sim, 1e-30))
    err_db = abs(sim_refl_to_direct_db - true_refl_to_direct_db)

    denom_corr = math.sqrt(float(np.sum(ir ** 2) * np.sum(ir_ref ** 2)))
    waveform_corr = float(np.sum(ir * ir_ref) / denom_corr) if denom_corr > 1e-30 else 0.0

    return GateResult(
        gate_id="T1.5",
        title="Exact Allen & Berkley shoebox ISM waveform & reflected/direct energy (order 3)",
        passed=(err_db <= 0.25) and (waveform_corr >= 0.995),
        metric_summary=(f"refl/direct = {sim_refl_to_direct_db:+.2f} dB (analytical {true_refl_to_direct_db:+.2f} dB, "
                        f"err {err_db:.2f} dB), corr = {waveform_corr:.4f}"),
        threshold_summary="energy error <= 0.25 dB and waveform correlation >= 0.995",
        details={"expected_image_count": len(expected_arrivals),
                 "analytical_refl_to_direct_db": round(true_refl_to_direct_db, 3),
                 "simulated_refl_to_direct_db": round(sim_refl_to_direct_db, 3),
                 "error_db": round(err_db, 3),
                 "waveform_correlation": round(waveform_corr, 5)},
    )


def gate_ism_rt_crossover_invariance(root: Path) -> GateResult:
    wdir = root / "t1_crossover"
    wdir.mkdir(parents=True, exist_ok=True)
    obj = wdir / "faceted.obj"
    write_faceted_hall_obj(obj, 14.0, 11.0, 7.0, nx=6, ny=5, nz=4)
    mats = {"mat_wall": make_material_dict(0.15, scattering=0.15)}

    orders = [1, 3, 6]
    c80_1k, edt_1k, t20_1k, drr_db = {}, {}, {}, {}
    src = [3.1, 2.7, 1.8]
    lis = [10.4, 8.1, 2.4]
    t_direct = float(np.linalg.norm(np.subtract(lis, src))) / SPEED_OF_SOUND
    split_idx = int((t_direct + 0.0025) * SAMPLE_RATE)

    for order in orders:
        sub = wdir / f"ord_{order}"
        sub.mkdir(parents=True, exist_ok=True)
        shutil.copy2(obj, sub / obj.name)
        wavs, _ = build_and_run_project(
            sub, sub / obj.name, mats,
            {"S": src}, {"L": (lis, 0.0)},
            ["--method", "ray", "--receiver", "omni", "--air-absorption", "on",
             "--mesh-simplification", "off", "--max-order", str(order), "--n-rays", "60000"],
        )
        ir = wavs["L_from_S"][:, 0]
        p = metrics.band_parameters(ir, SAMPLE_RATE, 1, (1000, 1000), measured=False)
        c80_1k[order] = float(p["C80"][0])
        edt_1k[order] = float(p["EDT"][0])
        t20_1k[order] = float(p["T20"][0])
        # Total-to-direct energy ratio (invariant to shared peak normalization!)
        e_dir = float(np.sum(ir[:split_idx] ** 2))
        e_tot = float(np.sum(ir ** 2))
        drr_db[order] = 10.0 * math.log10(max(e_tot, 1e-30) / max(e_dir, 1e-30))

    c80_spread = max(c80_1k.values()) - min(c80_1k.values())
    edt_mean = float(np.mean(list(edt_1k.values())))
    edt_rel_spread = (max(edt_1k.values()) - min(edt_1k.values())) / max(edt_mean, 1e-6)
    e_spread = max(drr_db.values()) - min(drr_db.values())

    return GateResult(
        gate_id="T1.6",
        title="ISM + RT energy conservation across maxOrder = 1, 3, 6 (>120 planes)",
        passed=(c80_spread <= 0.9) and (edt_rel_spread <= 0.10) and (e_spread <= 0.5),
        metric_summary=(f"C80 spread={c80_spread:.2f} dB, EDT spread={edt_rel_spread*100:.1f}%, "
                        f"tot/dir spread={e_spread:.2f} dB"),
        threshold_summary="C80 spread <= 0.9 dB, EDT spread <= 10%, energy spread <= 0.5 dB",
        details={"C80_1kHz_db": c80_1k, "EDT_1kHz_s": edt_1k, "T20_1kHz_s": t20_1k, "tot_to_direct_db": drr_db},
    )


def gate_eyring_across_scales(root: Path) -> GateResult:
    wdir = root / "t1_scales"
    wdir.mkdir(parents=True, exist_ok=True)

    specs = [
        ("small_reverb", (3.5, 2.8, 2.5), 0.06, [0.9, 0.8, 1.0], [2.6, 2.0, 1.6]),
        ("medium_room", (8.0, 6.5, 3.5), 0.18, [1.8, 1.6, 1.3], [6.2, 4.8, 1.8]),
        ("large_hall", (22.0, 16.0, 11.0), 0.15, [4.0, 4.5, 2.0], [17.0, 11.5, 3.2]),
    ]
    worst_t20_err = 0.0
    worst_t30_t20_gap = 0.0
    room_reports = {}

    for name, (lx, ly, lz), alpha, src, lis in specs:
        sub = wdir / name
        sub.mkdir(parents=True, exist_ok=True)
        obj = sub / "box.obj"
        write_box_obj(obj, lx, ly, lz)
        mats = {"mat_wall": make_material_dict(alpha, scattering=0.95)}
        wavs, _ = build_and_run_project(
            sub, obj, mats, {"S": src}, {"L": (lis, 0.0)},
            ["--method", "ray", "--receiver", "omni", "--air-absorption", "off",
             "--mesh-simplification", "off", "--max-order", "2", "--n-rays", "50000"],
        )
        ir = wavs["L_from_S"][:, 0]
        p = metrics.band_parameters(ir, SAMPLE_RATE, 1, (500, 2000), measured=False)
        t20 = float(np.nanmean(p["T20"]))
        t30 = float(np.nanmean(p["T30"]))
        V = lx * ly * lz
        S = 2.0 * (lx * ly + ly * lz + lz * lx)
        # Note: in a cuboid, Kuttruff gamma^2 ~= 0.35 adds ~0.5*gamma^2*alpha (~1-3%) over Eyring; 10% gate covers it cleanly
        t_eyr = eyring_t60(V, S, alpha, 0.0)
        err20 = abs(t20 - t_eyr) / t_eyr if np.isfinite(t20) else 1.0
        gap30 = abs(t30 - t20) / max(t20, 1e-6) if (np.isfinite(t30) and np.isfinite(t20)) else 1.0
        worst_t20_err = max(worst_t20_err, err20)
        worst_t30_t20_gap = max(worst_t30_t20_gap, gap30)
        room_reports[name] = {
            "eyring_s": round(t_eyr, 3), "T20_s": round(t20, 3), "T30_s": round(t30, 3),
            "T20_rel_err": round(err20, 3), "T30_vs_T20_rel_diff": round(gap30, 3),
        }

    return GateResult(
        gate_id="T1.7",
        title="Diffuse decay accuracy & full T30 tail across small/medium/large rooms",
        passed=(worst_t20_err <= 0.10) and (worst_t30_t20_gap <= 0.07),
        metric_summary=f"worst T20 err = {worst_t20_err*100:.1f}%, worst |T30-T20|/T20 = {worst_t30_t20_gap*100:.1f}%",
        threshold_summary="T20 err <= 10% vs Eyring, |T30 - T20|/T20 <= 7%",
        details=room_reports,
    )


def gate_iso9613_air_absorption(root: Path) -> GateResult:
    wdir = root / "t1_air"
    wdir.mkdir(parents=True, exist_ok=True)
    lx, ly, lz = 24.0, 19.0, 13.0

    # Part A: Diffuse decay air attenuation at standard (20 C / 50% RH) and dry BRAS CR4 (20.9 C / 37.5% RH)
    climates = [
        ("std_20C_50RH", 20.0, 50.0, (2000, 4000)),
        ("dry_20.9C_37.5RH", 20.9, 37.5, (2000, 4000, 8000)),
    ]
    results = {}
    est_m = {}
    true_m = {}
    errs = {}

    for label, temp_c, rh_pct, freqs_hz in climates:
        c_sound = 343.0 if abs(temp_c - 20.0) < 1e-3 else 331.3 * math.sqrt(1.0 + temp_c / 273.15)
        c_factor = 4.0 * c_sound / (24.0 * math.log(10.0))
        sub_res = {}
        for air_state in ("off", "on"):
            sub = wdir / f"{label}_{air_state}"
            sub.mkdir(parents=True, exist_ok=True)
            obj = sub / "box.obj"
            write_box_obj(obj, lx, ly, lz)
            mats = {"mat_wall": make_material_dict(0.04, scattering=0.95)}
            wavs, _ = build_and_run_project(
                sub, obj, mats,
                {"S": [4.0, 4.0, 2.5]}, {"L": ([19.0, 14.0, 3.5], 0.0)},
                ["--method", "ray", "--receiver", "omni", "--air-absorption", air_state,
                 "--temperature", str(temp_c), "--humidity", str(rh_pct),
                 "--mesh-simplification", "off", "--max-order", "2", "--n-rays", "50000"],
            )
            ir = wavs["L_from_S"][:, 0]
            p = metrics.band_parameters(ir, SAMPLE_RATE, 3, (1000, 8000), measured=False)
            sub_res[air_state] = dict(zip([int(round(b)) for b in p["bands_hz"]], p["T20"]))
        results[label] = sub_res
        for f in freqs_hz:
            delta_inv_t = (1.0 / sub_res["on"][f]) - (1.0 / sub_res["off"][f])
            m_sim = delta_inv_t / c_factor
            m_iso = iso9613_energy_coeff(f, temp_c, rh_pct)
            key = f"{label}_{f}Hz"
            est_m[key] = round(m_sim, 5)
            true_m[key] = round(m_iso, 5)
            errs[key] = round(abs(m_sim - m_iso) / m_iso, 3)

    # Part B: Direct-sound (ISM order 0) air attenuation over 20 m at 20.9 C / 37.5% RH (4 kHz & 8 kHz)
    dir_specs = {}
    for air_state in ("off", "on"):
        sub = wdir / f"direct_{air_state}"
        sub.mkdir(parents=True, exist_ok=True)
        obj = sub / "free.obj"
        write_free_field_obj(obj)
        wavs, _ = build_and_run_project(
            sub, obj, {"mat_anechoic": make_material_dict(1.0, 0.0)},
            {"S": [0.0, 0.0, 0.0]}, {"L": ([20.0, 0.0, 0.0], 0.0)},
            ["--method", "ray", "--receiver", "omni", "--air-absorption", air_state,
             "--temperature", "20.9", "--humidity", "37.5",
             "--mesh-simplification", "off", "--max-order", "0", "--n-rays", "0"],
        )
        dir_specs[air_state] = metrics.spectral_profile_rel_1k_db(wavs["L_from_S"][:, 0], SAMPLE_RATE)

    direct_errs_db = {}
    for f in (4000, 8000):
        # Difference relative to 1 kHz removes shared peak normalization cleanly
        sim_delta_db = dir_specs["on"][str(f)] - dir_specs["off"][str(f)]
        m_f = iso9613_energy_coeff(f, 20.9, 37.5)
        m_1k = iso9613_energy_coeff(1000.0, 20.9, 37.5)
        ref_delta_db = -10.0 / math.log(10.0) * (m_f - m_1k) * 20.0
        direct_errs_db[f"{f}Hz"] = round(abs(sim_delta_db - ref_delta_db), 3)

    worst_err = max(errs.values())
    worst_direct_db = max(direct_errs_db.values())
    return GateResult(
        gate_id="T1.8",
        title="ISO 9613-1 air absorption across climates (20°C/50% & 20.9°C/37.5%, direct + diffuse)",
        passed=(worst_err <= 0.12) and (worst_direct_db <= 0.20),
        metric_summary=(
            f"m_4k(20°C/50%)={est_m['std_20C_50RH_4000Hz']:.5f}, "
            f"m_4k(20.9°C/37.5%)={est_m['dry_20.9C_37.5RH_4000Hz']:.5f} (ISO {true_m['dry_20.9C_37.5RH_4000Hz']:.5f}), "
            f"worst decay err {worst_err*100:.1f}%, direct err {worst_direct_db:.2f} dB"
        ),
        threshold_summary="diffuse m err <= 12% across 2/4/8 kHz & climates, direct 20 m err <= 0.20 dB",
        details={
            "estimated_m_np_per_m": est_m,
            "iso9613_m_np_per_m": true_m,
            "rel_errors": errs,
            "direct_20m_abs_err_db": direct_errs_db,
        },
    )


def gate_late_tail_smoothness(root: Path) -> GateResult:
    wdir = root / "t1_tail_quality"
    wdir.mkdir(parents=True, exist_ok=True)
    obj = wdir / "hall.obj"
    write_box_obj(obj, 25.0, 20.0, 14.0)  # 7000 m^3 auditorium
    mats = {"mat_wall": make_material_dict(0.12, scattering=0.5)}
    # Tested specifically at DEFAULT ray count (10,000) so normal users hear smooth reverb!
    wavs, _ = build_and_run_project(
        wdir, obj, mats,
        {"S": [5.0, 6.0, 2.0]}, {"L": ([19.0, 14.0, 2.5], 0.0)},
        ["--method", "ray", "--receiver", "omni", "--air-absorption", "on",
         "--mesh-simplification", "off", "--max-order", "3", "--n-rays", "10000"],
    )
    ir = wavs["L_from_S"][:, 0]

    # Evaluate kurtosis and NED across 100 ms windows in [0.25s, 1.15s] (removing slow exponential envelope)
    kurtoses = []
    neds = []
    for t0 in np.arange(0.25, 1.06, 0.10):
        seg = ir[int(t0 * SAMPLE_RATE) : int((t0 + 0.10) * SAMPLE_RATE)]
        if len(seg) < 100 or np.std(seg) < 1e-9:
            continue
        kurtoses.append(float(np.mean((seg / np.std(seg)) ** 4)))
        neds.append(normalized_echo_density(seg, SAMPLE_RATE, win_ms=20.0))

    med_kurt = float(np.median(kurtoses)) if kurtoses else 999.0
    med_ned = float(np.median(neds)) if neds else 0.0

    return GateResult(
        gate_id="T1.9",
        title="Perceptual late-tail Gaussianity & echo density at default 10k rays (V=7000 m³)",
        passed=(med_kurt <= 5.0) and (med_ned >= 0.85),
        metric_summary=f"median kurtosis = {med_kurt:.2f} (Gaussian=3.0), NED = {med_ned:.2f} (Gaussian=1.0)",
        threshold_summary="kurtosis <= 5.0 and NED >= 0.85 at 10,000 rays",
        details={"window_kurtoses": [round(k, 2) for k in kurtoses],
                 "window_neds": [round(n, 3) for n in neds],
                 "median_kurtosis": round(med_kurt, 2), "median_ned": round(med_ned, 3)},
    )


def gate_binaural_itd_and_ild(root: Path) -> GateResult:
    wdir = root / "t1_binaural_free"
    wdir.mkdir(parents=True, exist_ok=True)
    obj = wdir / "free.obj"
    write_free_field_obj(obj)
    mats = {"mat_anechoic": make_material_dict(1.0, 0.0)}

    # Listener at origin facing +X (yaw = 0 => forward = +X, right = -Y? Let's check PlacedPoint::getForwardDirection!)
    # Wait: test azimuths by placing 1 source at (3, 0, 0) and rotating listener yaw, OR placing listeners around source!
    # Placing 1 source at (0, 0, 0) and listeners on a 3m circle with fixed yaw=0 tests exact geometry cleanly:
    # Let's check listener forward=(1,0,0), up=(0,0,1) => right = forward x up = (0, -1, 0).
    # So relative to listener at L with forward=(1,0,0) and right=(0,-1,0), a source at L + 3*(cos az, -sin az, 0)
    # is at azimuth `az` toward the right ear! Equivalent: source at (0,0,0), listener at (-3*cos az, +3*sin az, 0) with yaw=0!
    azimuths_deg = [0, 15, 30, 45, 60, 75, 90, 120, 150, 180]
    listeners = {}
    for az in azimuths_deg:
        rad = math.radians(az)
        # vector from listener to source(0,0,0) should be 3*(cos rad, -sin rad, 0)
        lx = -3.0 * math.cos(rad)
        ly = 3.0 * math.sin(rad)
        listeners[f"AZ{az}"] = ([lx, ly, 0.0], 0.0)

    wavs, _ = build_and_run_project(
        wdir, obj, mats, {"S": [0.0, 0.0, 0.0]}, listeners,
        ["--method", "ray", "--receiver", "binaural", "--air-absorption", "off",
         "--mesh-simplification", "off", "--max-order", "1", "--n-rays", "0"],
    )

    itd_sim_ms, itd_ref_ms, itd_err_ms = {}, {}, {}
    ild_90_db = {}

    for az in azimuths_deg:
        st = wavs[f"AZ{az}_from_S"]
        left, right = st[:, 0], st[:, 1]
        # Sub-sample ITD via low-pass (<1.5 kHz) cross-correlation with 16x FFT upsampling
        b_lp, a_lp = signal.butter(4, 1500.0 / (0.5 * SAMPLE_RATE), btype="low")
        l_lp = signal.filtfilt(b_lp, a_lp, left)
        r_lp = signal.filtfilt(b_lp, a_lp, right)
        up = 16
        l_up = signal.resample(l_lp, len(l_lp) * up)
        r_up = signal.resample(r_lp, len(r_lp) * up)
        cc = signal.correlate(l_up, r_up, mode="full")
        lag = int(np.argmax(cc)) - (len(l_up) - 1)
        # positive lag means left arrives AFTER right => source is on right => positive ITD
        sim_s = lag / (SAMPLE_RATE * up)
        ref_s = woodworth_itd_s(math.radians(az))
        itd_sim_ms[str(az)] = round(sim_s * 1e3, 3)
        itd_ref_ms[str(az)] = round(ref_s * 1e3, 3)
        itd_err_ms[str(az)] = round(abs(sim_s - ref_s) * 1e3, 3)

        if az == 90:
            b_l, nom = metrics.band_signals(left, SAMPLE_RATE, 1, (125, 4000))
            b_r, _ = metrics.band_signals(right, SAMPLE_RATE, 1, (125, 4000))
            for bi, f in enumerate(nom):
                el = float(np.sum(b_l.time[bi] ** 2))
                er = float(np.sum(b_r.time[bi] ** 2))
                ild_90_db[str(int(f))] = round(10.0 * math.log10(max(er, 1e-30) / max(el, 1e-30)), 2)

    max_itd_err_ms = max(itd_err_ms.values())
    ild_vals = [ild_90_db[str(f)] for f in OCTAVE_BANDS_HZ]
    ild_monotonic = all(ild_vals[i] <= ild_vals[i + 1] + 0.2 for i in range(len(ild_vals) - 1)) and (ild_vals[-1] >= 8.0)

    return GateResult(
        gate_id="T1.10",
        title="Binaural free-field Woodworth ITD (0°..180°) & monotonic octave ILD",
        passed=(max_itd_err_ms <= 0.06) and ild_monotonic,
        metric_summary=f"max ITD err = {max_itd_err_ms:.3f} ms (90°: sim {itd_sim_ms['90']:.3f} vs ref {itd_ref_ms['90']:.3f} ms), ILD@90° 4k={ild_90_db['4000']} dB",
        threshold_summary="max ITD err <= 0.060 ms vs Woodworth, monotonic ILD >= 8 dB at 4 kHz",
        details={"itd_sim_ms": itd_sim_ms, "itd_woodworth_ms": itd_ref_ms,
                 "itd_abs_err_ms": itd_err_ms, "ild_90deg_db": ild_90_db},
    )


def gate_binaural_diffuse_coherence(root: Path) -> GateResult:
    wdir = root / "t1_binaural_iacc"
    wdir.mkdir(parents=True, exist_ok=True)
    obj = wdir / "room.obj"
    write_box_obj(obj, 9.0, 7.5, 5.5)
    mats = {"mat_wall": make_material_dict(0.10, scattering=0.85)}
    wavs, _ = build_and_run_project(
        wdir, obj, mats,
        {"S": [2.0, 2.1, 1.7]}, {"L": ([6.8, 5.2, 1.6], 25.0)},
        ["--method", "ray", "--receiver", "binaural", "--air-absorption", "on",
         "--mesh-simplification", "off", "--max-order", "2", "--n-rays", "40000"],
    )
    st = wavs["L_from_S"]
    left, right = st[:, 0], st[:, 1]
    b_l, nom = metrics.band_signals(left, SAMPLE_RATE, 1, (125, 4000))
    b_r, _ = metrics.band_signals(right, SAMPLE_RATE, 1, (125, 4000))

    i0, i1 = int(0.15 * SAMPLE_RATE), min(b_l.n_samples, int(0.90 * SAMPLE_RATE))
    coherence_zero_lag = {}
    for bi, f in enumerate(nom):
        sl = b_l.time[bi, i0:i1]
        sr = b_r.time[bi, i0:i1]
        denom = math.sqrt(float(np.sum(sl ** 2) * np.sum(sr ** 2)))
        c0 = float(np.sum(sl * sr) / denom) if denom > 1e-30 else 0.0
        coherence_zero_lag[str(int(f))] = round(c0, 3)

    # Theoretical diffuse-field zero-lag coherence sinc(2*pi*f*d_eff/c) with d_eff ~= 0.18 m:
    # 125 Hz -> ~0.92, 250 Hz -> ~0.72, 2000-4000 Hz -> |c| < 0.25
    c125 = coherence_zero_lag["125"]
    c250 = coherence_zero_lag["250"]
    c2k = coherence_zero_lag["2000"]
    c4k = coherence_zero_lag["4000"]
    passed = (c125 >= 0.70) and (c250 >= 0.45) and (abs(c2k) <= 0.30) and (abs(c4k) <= 0.30)

    return GateResult(
        gate_id="T1.11",
        title="Binaural diffuse-field interaural coherence sinc(k·d) across octaves",
        passed=passed,
        metric_summary=f"coherence: 125Hz={c125:+.2f}, 250Hz={c250:+.2f}, 2kHz={c2k:+.2f}, 4kHz={c4k:+.2f}",
        threshold_summary="125 Hz >= 0.70, 250 Hz >= 0.45, |2–4 kHz| <= 0.30",
        details={"zero_lag_interaural_coherence_late": coherence_zero_lag},
    )


def gate_internal_metrics_and_simplifier(root: Path) -> GateResult:
    wdir = root / "t1_metrics_simp"
    wdir.mkdir(parents=True, exist_ok=True)

    # Subdivided 1200-triangle hall (10x10x2*6 = 1200 tris), listener 16 m from source (~47 ms pre-delay)
    results = {}
    for simp in ("off", "on"):
        sub = wdir / f"simp_{simp}"
        sub.mkdir(parents=True, exist_ok=True)
        obj = sub / "hall.obj"
        write_box_obj(obj, 22.0, 15.0, 9.0, subdiv=10)
        mats = {"mat_wall": make_material_dict(0.18, scattering=0.8)}
        wavs, mjson = build_and_run_project(
            sub, obj, mats,
            {"S": [2.0, 2.5, 1.8]}, {"L": ([18.5, 11.0, 2.2], 0.0)},
            ["--method", "ray", "--receiver", "omni", "--air-absorption", "on",
             "--mesh-simplification", simp, "--max-order", "2", "--n-rays", "30000"],
        )
        ir = wavs["L_from_S"][:, 0]
        # Reference broadband EDT shifted to direct-sound arrival (ISO 3382)
        start = int(np.ravel(pf.dsp.find_impulse_response_start(pf.Signal(ir, SAMPLE_RATE), threshold=20))[0])
        e = ir[start:] ** 2
        edc = np.cumsum(e[::-1])[::-1]
        edc_db = 10.0 * np.log10(np.maximum(edc / max(edc[0], 1e-30), 1e-30))
        below = np.flatnonzero(edc_db <= -10.0)
        if len(below) > 0 and int(below[0]) >= 2:
            i10 = int(below[0])
            t_ax = np.arange(i10 + 1) / SAMPLE_RATE
            slope, _ = np.polyfit(t_ax, edc_db[: i10 + 1], 1)
            edt_iso = float(-60.0 / slope) if slope < -1e-9 else float("nan")
        else:
            edt_iso = float("nan")

        internal_rt = mjson["pairs"][0]["reverberation_time"]
        results[simp] = {
            "internal_EDT_s": round(float(internal_rt["EDT"]), 3),
            "iso3382_EDT_s": round(edt_iso, 3),
            "internal_T20_s": round(float(internal_rt["T20"]), 3),
        }

    edt_err = abs(results["off"]["internal_EDT_s"] - results["off"]["iso3382_EDT_s"]) / max(results["off"]["iso3382_EDT_s"], 1e-6)
    simp_drift = abs(results["on"]["internal_T20_s"] - results["off"]["internal_T20_s"]) / max(results["off"]["internal_T20_s"], 1e-6)

    return GateResult(
        gate_id="T1.12",
        title="Internal AcousticMetrics EDT pre-delay invariance & MeshSimplifier fidelity",
        passed=(edt_err <= 0.08) and (simp_drift <= 0.05),
        metric_summary=(f"internal EDT={results['off']['internal_EDT_s']:.2f}s vs ISO={results['off']['iso3382_EDT_s']:.2f}s "
                        f"({edt_err*100:.1f}% err); simplifier T20 drift={simp_drift*100:.1f}%"),
        threshold_summary="EDT pre-delay error <= 8%, simplifier T20 drift <= 5%",
        details=results | {"edt_rel_err": round(edt_err, 3), "simplifier_t20_rel_drift": round(simp_drift, 3)},
    )


def gate_surface_reflection_scattering(root: Path) -> GateResult:
    """Verify specular reflection amplitude sqrt((1-a)(1-s)) and total reflected energy conservation."""
    wdir = root / "t1_reflection_scat"
    wdir.mkdir(parents=True, exist_ok=True)
    lx, ly, lz = 10.0, 8.0, 6.0
    alpha = 0.20
    obj = wdir / "box.obj"
    write_box_obj(obj, lx, ly, lz)

    # S=(5,4,1.5), L=(5,4,3.0) => direct d=1.5m (4.37ms), floor d=4.5m (13.12ms), next wall d=7.5m (21.87ms)
    src = [5.0, 4.0, 1.5]
    lis = [5.0, 4.0, 3.0]
    # Direct d=1.5m (4.37ms), floor d=4.5m (13.12ms), nearest side wall x=0/10 d=5.22m (15.22ms)
    w_dir = (int(0.0020 * SAMPLE_RATE), int(0.0070 * SAMPLE_RATE))
    w_flr = (int(0.0115 * SAMPLE_RATE), int(0.0143 * SAMPLE_RATE))

    spec_errs_db = {}
    spec_s1_db = 0.0
    full_t20 = {}
    full_etot_db = {}

    for scat in (0.0, 0.3, 0.7, 1.0):
        mats = {"mat_wall": make_material_dict(alpha, scattering=scat)}
        # Part A: Pure ISM order-1 specular reflection amplitude scaling
        sub_ism = wdir / f"ism_s{int(scat*10)}"
        sub_ism.mkdir(parents=True, exist_ok=True)
        wavs_ism, _ = build_and_run_project(
            sub_ism, obj, mats, {"S": src}, {"L": (lis, 0.0)},
            ["--method", "ray", "--receiver", "omni", "--air-absorption", "off",
             "--mesh-simplification", "off", "--max-order", "1", "--n-rays", "0"],
        )
        ir = wavs_ism["L_from_S"][:, 0]
        e_dir = float(np.sum(ir[w_dir[0]:w_dir[1]] ** 2))
        e_flr = float(np.sum(ir[w_flr[0]:w_flr[1]] ** 2))
        ratio_db = 10.0 * math.log10(max(e_flr, 1e-30) / max(e_dir, 1e-30))
        if scat < 1.0:
            expected_db = 10.0 * math.log10((1.0 - alpha) * (1.0 - scat) * (1.5 / 4.5) ** 2)
            spec_errs_db[f"s={scat}"] = round(abs(ratio_db - expected_db), 3)
        else:
            spec_s1_db = round(ratio_db, 1)

        # Part B: Full hybrid ISM + RayTracer total energy & T20 conservation across scattering sweep
        sub_full = wdir / f"full_s{int(scat*10)}"
        sub_full.mkdir(parents=True, exist_ok=True)
        wavs_full, _ = build_and_run_project(
            sub_full, obj, mats, {"S": [2.2, 2.4, 1.8]}, {"L": ([7.5, 5.4, 3.6], 0.0)},
            ["--method", "ray", "--receiver", "omni", "--air-absorption", "off",
             "--mesh-simplification", "off", "--max-order", "2", "--n-rays", "40000"],
        )
        ir_f = wavs_full["L_from_S"][:, 0]
        p = metrics.band_parameters(ir_f, SAMPLE_RATE, 1, (500, 2000), measured=False)
        full_t20[f"s={scat}"] = round(float(np.nanmean(p["T20"])), 3)
        t_dir_f = float(np.linalg.norm(np.subtract([7.5, 5.4, 3.6], [2.2, 2.4, 1.8]))) / SPEED_OF_SOUND
        sp_idx = int((t_dir_f + 0.0025) * SAMPLE_RATE)
        full_etot_db[f"s={scat}"] = round(
            10.0 * math.log10(max(float(np.sum(ir_f ** 2)), 1e-30) / max(float(np.sum(ir_f[:sp_idx] ** 2)), 1e-30)), 3
        )

    max_spec_err = max(spec_errs_db.values())
    # Ergodic scattering (s >= 0.3) converges to diffuse T20 (s = 0.0 in a cuboid retains longer axial modes),
    # while total reflected energy E_tot/E_dir is strictly conserved across ALL s in [0.0, 1.0].
    ergodic_t20 = [full_t20[f"s={s}"] for s in (0.3, 0.7, 1.0)]
    t20_spread = (max(ergodic_t20) - min(ergodic_t20)) / max(float(np.mean(ergodic_t20)), 1e-6)
    e_spread = max(full_etot_db.values()) - min(full_etot_db.values())

    passed = (max_spec_err <= 0.15) and (spec_s1_db <= -60.0) and (t20_spread <= 0.05) and (e_spread <= 0.40)
    return GateResult(
        gate_id="T1.13",
        title="Surface reflection: specular sqrt((1-α)(1-s)) & ISM+RT scattering energy conservation",
        passed=passed,
        metric_summary=(
            f"specular err={max_spec_err:.2f} dB (s=1: {spec_s1_db:.0f} dB), "
            f"ergodic T20 spread={t20_spread*100:.1f}%, E_tot/E_dir spread={e_spread:.2f} dB"
        ),
        threshold_summary="specular err <= 0.15 dB, s=1 <= -60 dB, ergodic T20 spread <= 5%, E spread <= 0.40 dB",
        details={
            "specular_abs_err_db": spec_errs_db,
            "specular_at_s1_db": spec_s1_db,
            "full_T20_s": full_t20,
            "full_tot_to_direct_db": full_etot_db,
            "t20_rel_spread": round(t20_spread, 4),
            "energy_spread_db": round(e_spread, 3),
        },
    )


def gate_surface_absorption_and_tjunction(root: Path) -> GateResult:
    """Verify multi-material coplanar + non-manifold T-junction assignment & surface absorption physics."""
    wdir = root / "t1_abs_tjunc"
    wdir.mkdir(parents=True, exist_ok=True)
    lx, ly, lz = 10.0, 8.0, 6.0
    obj = wdir / "tjunc_room.obj"

    # Build a 10x8x6 m box where:
    # - Floor (z=0) is split at x=5 into two coplanar materials: mat_low_abs (x in [0,5]) & mat_high_abs (x in [5,10])
    # - A non-manifold T-junction baffle (mat_baffle, z in [0, 0.25]) shares edge (5,0,0)-(5,8,0) with both floor halves
    # - Ceiling is mat_ceil, side walls are mat_wall
    lines = ["# Multi-material coplanar + T-junction room"]
    verts: list[tuple[float, float, float]] = []
    vmap: dict[tuple[float, float, float], int] = {}

    def vid(x: float, y: float, z: float) -> int:
        k = (round(x, 5), round(y, 5), round(z, 5))
        if k not in vmap:
            verts.append(k)
            vmap[k] = len(verts)
        return vmap[k]

    mat_faces: dict[str, list[tuple[int, int, int]]] = {
        "mat_low_abs": [], "mat_high_abs": [], "mat_baffle": [], "mat_wall": [], "mat_ceil": [],
    }

    def add_quad(mat: str, p0, p1, p2, p3):
        a, b, c, d = vid(*p0), vid(*p1), vid(*p2), vid(*p3)
        mat_faces[mat].append((a, b, c))
        mat_faces[mat].append((a, c, d))

    # Split floor at x=5 (normals +Z)
    add_quad("mat_low_abs",  (0, 0, 0), (5, 0, 0), (5, ly, 0), (0, ly, 0))
    add_quad("mat_high_abs", (5, 0, 0), (lx, 0, 0), (lx, ly, 0), (5, ly, 0))
    # Non-manifold T-junction curb sharing edge (5,0,0)-(5,ly,0)
    add_quad("mat_baffle",   (5, 0, 0), (5, ly, 0), (5, ly, 0.25), (5, 0, 0.25))
    # Ceiling (normal -Z)
    add_quad("mat_ceil",     (0, 0, lz), (0, ly, lz), (lx, ly, lz), (lx, 0, lz))
    # Side walls (split along x=5 on y=0 and y=ly so vertices match floor seam cleanly)
    add_quad("mat_wall", (0, 0, 0), (0, 0, lz), (5, 0, lz), (5, 0, 0))
    add_quad("mat_wall", (5, 0, 0), (5, 0, lz), (lx, 0, lz), (lx, 0, 0))
    add_quad("mat_wall", (0, ly, 0), (5, ly, 0), (5, ly, lz), (0, ly, lz))
    add_quad("mat_wall", (5, ly, 0), (lx, ly, 0), (lx, ly, lz), (5, ly, lz))
    add_quad("mat_wall", (0, 0, 0), (0, ly, 0), (0, ly, lz), (0, 0, lz))
    add_quad("mat_wall", (lx, 0, 0), (lx, 0, lz), (lx, ly, lz), (lx, ly, 0))

    for x, y, z in verts:
        lines.append(f"v {x:.6f} {y:.6f} {z:.6f}")
    for mname, tris in mat_faces.items():
        lines.append(f"usemtl {mname}")
        for a, b, c in tris:
            lines.append(f"f {a} {b} {c}")
    obj.write_text("\n".join(lines) + "\n", encoding="utf-8")

    # Check 1: SurfaceGrouper triangle & material parity across coplanar + T-junction edges
    surfs = json.loads(subprocess.check_output([str(SEICHE_CLI), "--list-surfaces", str(obj)], text=True))
    cli_tris: dict[str, int] = {}
    for s in surfs:
        cli_tris[s["materialName"]] = cli_tris.get(s["materialName"], 0) + int(s["triangleCount"])
    expected_tris = {k: len(v) for k, v in mat_faces.items()}
    leaked_tris = sum(abs(cli_tris.get(k, 0) - expected_tris[k]) for k in expected_tris)

    # Check 2: Direct 1st-order reflection absorption contrast over mat_low_abs (0.05) vs mat_high_abs (0.85)
    a_low, a_high = 0.05, 0.85
    mats_spec = {
        "mat_low_abs":  make_material_dict(a_low, scattering=0.0),
        "mat_high_abs": make_material_dict(a_high, scattering=0.0),
        "mat_baffle":   make_material_dict(0.50, scattering=0.2),
        "mat_wall":     make_material_dict(0.20, scattering=0.0),
        "mat_ceil":     make_material_dict(0.65, scattering=0.0),
    }
    sub_refl = wdir / "refl"
    sub_refl.mkdir(parents=True, exist_ok=True)
    wavs_r, _ = build_and_run_project(
        sub_refl, obj, mats_spec,
        {"SLow": [2.5, 4.0, 1.5], "SHigh": [7.5, 4.0, 1.5]},
        {"LLow": ([2.5, 4.0, 3.0], 0.0), "LHigh": ([7.5, 4.0, 3.0], 0.0)},
        ["--method", "ray", "--receiver", "omni", "--air-absorption", "off",
         "--mesh-simplification", "off", "--max-order", "1", "--n-rays", "0"],
    )
    # Direct d=1.5m (4.37ms), floor d=4.5m (13.12ms), nearest side wall x=0/10 d=5.22m (15.22ms)
    w_dir = (int(0.0020 * SAMPLE_RATE), int(0.0070 * SAMPLE_RATE))
    w_flr = (int(0.0115 * SAMPLE_RATE), int(0.0143 * SAMPLE_RATE))

    def flr_over_dir_db(ir: np.ndarray) -> float:
        return 10.0 * math.log10(
            max(float(np.sum(ir[w_flr[0]:w_flr[1]] ** 2)), 1e-30) /
            max(float(np.sum(ir[w_dir[0]:w_dir[1]] ** 2)), 1e-30)
        )

    db_low = flr_over_dir_db(wavs_r["LLow_from_SLow"][:, 0])
    db_high = flr_over_dir_db(wavs_r["LHigh_from_SHigh"][:, 0])
    ref_low = 10.0 * math.log10((1.0 - a_low) * (1.5 / 4.5) ** 2)
    ref_high = 10.0 * math.log10((1.0 - a_high) * (1.5 / 4.5) ** 2)
    contrast_err_db = abs((db_high - db_low) - (ref_high - ref_low))
    refl_err_db = max(abs(db_low - ref_low), abs(db_high - ref_high), contrast_err_db)

    # Check 3: Heterogeneous-wall diffuse decay accuracy (floor 0.05/0.85, walls 0.20, ceiling 0.65)
    sub_diff = wdir / "diffuse"
    sub_diff.mkdir(parents=True, exist_ok=True)
    mats_diff = {
        "mat_low_abs":  make_material_dict(0.05, scattering=0.95),
        "mat_high_abs": make_material_dict(0.45, scattering=0.95),
        "mat_baffle":   make_material_dict(0.30, scattering=0.95),
        "mat_wall":     make_material_dict(0.20, scattering=0.95),
        "mat_ceil":     make_material_dict(0.55, scattering=0.95),
    }
    wavs_d, _ = build_and_run_project(
        sub_diff, obj, mats_diff,
        {"S": [2.2, 2.5, 2.0]}, {"L": ([7.6, 5.6, 3.6], 0.0)},
        ["--method", "ray", "--receiver", "omni", "--air-absorption", "off",
         "--mesh-simplification", "off", "--max-order", "2", "--n-rays", "40000"],
    )
    ir_d = wavs_d["L_from_S"][:, 0]
    p_d = metrics.band_parameters(ir_d, SAMPLE_RATE, 1, (500, 2000), measured=False)
    t20_het = float(np.nanmean(p_d["T20"]))
    # Area-weighted effective absorption (40*0.05 + 40*0.45 + 2*2*0.30 (2-sided 2m^2 baffle? 1-sided in ray tracer -> 2*2=4m^2) + 216*0.20 + 80*0.55)
    s_tot = 40.0 + 40.0 + 4.0 + 216.0 + 80.0
    a_bar = (40.0 * 0.05 + 40.0 * 0.45 + 4.0 * 0.30 + 216.0 * 0.20 + 80.0 * 0.55) / s_tot
    t60_het_ref = kuttruff_box_t60(lx * ly * lz, s_tot, a_bar)
    het_err = abs(t20_het - t60_het_ref) / t60_het_ref

    passed = (leaked_tris == 0) and (refl_err_db <= 0.25) and (het_err <= 0.10)
    return GateResult(
        gate_id="T1.14",
        title="Surface absorption fidelity & non-manifold T-junction material parity",
        passed=passed,
        metric_summary=(
            f"T-junction leaked tris={leaked_tris}, reflection contrast={db_high-db_low:+.2f} dB "
            f"(ref {ref_high-ref_low:+.2f} dB, err {refl_err_db:.2f} dB), "
            f"hetero T20={t20_het:.2f}s (ref {t60_het_ref:.2f}s, {het_err*100:.1f}% err)"
        ),
        threshold_summary="0 leaked tris, reflection err <= 0.25 dB, heterogeneous T20 err <= 10%",
        details={
            "expected_tris_by_material": expected_tris,
            "cli_tris_by_material": cli_tris,
            "leaked_tris": leaked_tris,
            "floor_low_abs_db": round(db_low, 3),
            "floor_high_abs_db": round(db_high, 3),
            "expected_low_abs_db": round(ref_low, 3),
            "expected_high_abs_db": round(ref_high, 3),
            "max_reflection_err_db": round(refl_err_db, 3),
            "heterogeneous_T20_s": round(t20_het, 3),
            "heterogeneous_ref_T60_s": round(t60_het_ref, 3),
            "heterogeneous_rel_err": round(het_err, 4),
        },
    )


def git_description() -> str:
    commit = subprocess.run(["git", "rev-parse", "--short", "HEAD"], cwd=REPO_DIR,
                            capture_output=True, text=True).stdout.strip()
    dirty = subprocess.run(["git", "status", "--porcelain", "--", "src"], cwd=REPO_DIR,
                           capture_output=True, text=True).stdout.strip()
    return f"{commit}{' + uncommitted src changes' if dirty else ''}"


def run_all() -> list[GateResult]:
    if not SEICHE_CLI.exists():
        raise SystemExit(f"{SEICHE_CLI} not found; build with `cmake --build --preset release`")

    started = time.perf_counter()
    with tempfile.TemporaryDirectory(prefix="seiche_tier1_") as tmp:
        root = Path(tmp)
        g1, g2 = gate_free_field_frequency_and_phase(root)
        gates = [
            g1,
            g2,
            gate_inverse_square_law(root),
            gate_crossband_isolation(root),
            gate_allen_berkley_shoebox_ism(root),
            gate_ism_rt_crossover_invariance(root),
            gate_eyring_across_scales(root),
            gate_iso9613_air_absorption(root),
            gate_late_tail_smoothness(root),
            gate_binaural_itd_and_ild(root),
            gate_binaural_diffuse_coherence(root),
            gate_internal_metrics_and_simplifier(root),
            gate_surface_reflection_scattering(root),
            gate_surface_absorption_and_tjunction(root),
        ]
    elapsed = time.perf_counter() - started

    REPORTS_DIR.mkdir(parents=True, exist_ok=True)
    n_pass = sum(1 for g in gates if g.passed)
    lines = [
        "# Tier 1: Analytical & Perceptual Physics Validation",
        "",
        f"Generated {datetime.date.today().isoformat()} from Seiche `{git_description()}` in {elapsed:.1f} s.",
        f"**Score: {n_pass} / {len(gates)} gates passing.**",
        "",
        "| ID | Benchmark | Status | Measured | Gate |",
        "|---|---|---|---|---|",
    ]
    for g in gates:
        status = "PASS" if g.passed else "**FAIL**"
        lines.append(f"| {g.gate_id} | {g.title} | {status} | {g.metric_summary} | {g.threshold_summary} |")

    lines += ["", "## Detailed Diagnostics", ""]
    for g in gates:
        lines += [
            f"### {g.gate_id}: {g.title} ({'PASS' if g.passed else 'FAIL'})",
            "",
            f"- **Measured:** {g.metric_summary}",
            f"- **Criterion:** {g.threshold_summary}",
            "```json",
            json.dumps(g.details, indent=2),
            "```",
            "",
        ]

    md_path = REPORTS_DIR / "tier1-analytical.md"
    json_path = REPORTS_DIR / "tier1-results.json"
    md_path.write_text("\n".join(lines), encoding="utf-8")
    json_path.write_text(json.dumps({
        "seiche": git_description(),
        "elapsed_s": round(elapsed, 2),
        "passed_count": n_pass,
        "total_count": len(gates),
        "gates": [asdict(g) for g in gates],
    }, indent=2) + "\n", encoding="utf-8")

    print(f"Tier 1 complete in {elapsed:.1f}s: {n_pass}/{len(gates)} passed -> {md_path}")
    for g in gates:
        flag = "PASS" if g.passed else "FAIL"
        print(f"  [{flag}] {g.gate_id:5s} {g.title}: {g.metric_summary}")
    return gates


if __name__ == "__main__":
    gates = run_all()
    if any(not g.passed for g in gates):
        sys.exit(1)
