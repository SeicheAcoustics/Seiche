"""Render prepared Aalto Arni configurations with SeicheCLI and compare against measured RIRs.

    uv run --project validation python -I validation/arni_compare.py [--configs ...] [--rerun]

Compares Seiche omnidirectional simulations across 6 canonical variable-acoustics configurations
(from 0/55 closed panels = dead to 55/55 closed = live, including asymmetric wall-vs-ceiling
absorption) against measured swept-sine RIRs from Aalto University (Zenodo 6985104, Prawda 2022).

Writes:
  validation/reports/arni.md
  validation/reports/arni-results.json
  validation/reports/arni-sweep.png
"""

from __future__ import annotations

import argparse
import datetime
import json
import os

os.environ.setdefault("MPLCONFIGDIR", "/tmp/mpl_seiche")
import shutil
import subprocess
import sys
import time
from pathlib import Path

import matplotlib

matplotlib.use("Agg")
import matplotlib.pyplot as plt  # noqa: E402
import numpy as np  # noqa: E402
import soundfile as sf  # noqa: E402

sys.path.insert(0, str(Path(__file__).resolve().parent))
import metrics  # noqa: E402
from arni.scenes import (  # noqa: E402
    ARNI_CITATION,
    CONFIGS,
    DATA_DIR,
    GENERATED_DIR,
    HELD_OUT_CONFIGS,
    HUMIDITY_PERCENT,
    MATERIAL_SETS,
    MIC_POSITIONS,
    OCTAVE_BANDS_HZ,
    REPO_DIR,
    REPORTS_DIR,
    SEICHE_CLI,
    SOURCE_POSITIONS,
    TEMPERATURE_C,
)

COMMON_FLAGS = [
    "--method", "ray",
    "--receiver", "omni",
    "--mesh-simplification", "off",
    "--seed", "1",
    "--air-absorption", "on",
    "--temperature", f"{TEMPERATURE_C}",
    "--humidity", f"{HUMIDITY_PERCENT}",
]
SIM_CONFIGS = {
    "default": ["--max-order", "3", "--n-rays", "10000"],
    "hq": ["--max-order", "6", "--n-rays", "100000"],
}
OCTAVE_RANGE_HZ = (OCTAVE_BANDS_HZ[0], OCTAVE_BANDS_HZ[-1])
#: Primary evaluation bands in Prawda et al. (JASA 2022 Table II): 250 Hz – 4 kHz (indices 1..5).
PRIMARY_BAND_SLICE = slice(1, 6)

INK = "#191919"
INK_SECONDARY = "#666666"
GRID = "#e5e5e5"
SIM_COLORS = {"default": "#257de0", "hq": "#f47230"}


def git_description() -> str:
    commit = subprocess.run(["git", "rev-parse", "--short", "HEAD"], cwd=REPO_DIR,
                            capture_output=True, text=True).stdout.strip()
    dirty = subprocess.run(["git", "status", "--porcelain", "--", "src"], cwd=REPO_DIR,
                           capture_output=True, text=True).stdout.strip()
    return f"{commit}{' + uncommitted src changes' if dirty else ''}"


def speed_of_sound(temp_c: float) -> float:
    return 331.3 * np.sqrt(1.0 + temp_c / 273.15)


def read_measured_config(config_id: str) -> tuple[dict[str, np.ndarray], int]:
    cfg = CONFIGS[config_id]
    wav_dir = DATA_DIR / "rirs"
    out: dict[str, np.ndarray] = {}
    fs_out = 44100
    for mic in range(1, 6):
        prefix = f"IR_numClosed_{cfg.num_closed}_numComb_{cfg.num_comb}_mic_{mic}_sweep_"
        matches = sorted(wav_dir.glob(f"{prefix}*.wav"))
        if not matches:
            raise SystemExit(
                f"missing measured WAV for {config_id} mic {mic} in {wav_dir}; "
                "run `python3 validation/arni/fetch.py` first"
            )
        data, fs = sf.read(matches[0], always_2d=False)
        if data.ndim > 1:
            data = data[:, 0]
        out[f"M{mic}"] = np.asarray(data, dtype=float)
        fs_out = int(fs)
    return out, fs_out


def render_config(config_id: str, mat_set: str, sim_cfg: str, rerun: bool) -> tuple[Path, float | None]:
    cfg_dir = GENERATED_DIR / config_id
    room_path = cfg_dir / f"{config_id}_{mat_set}.room"
    if not room_path.exists():
        raise SystemExit(f"missing {room_path}; run `validation/arni/prepare.py` first")
    out_dir = cfg_dir / "runs" / f"{mat_set}-{sim_cfg}"
    if out_dir.exists() and not rerun:
        return out_dir, None
    shutil.rmtree(out_dir, ignore_errors=True)
    cmd = [str(SEICHE_CLI), "--project", str(room_path), "--output", str(out_dir),
           *COMMON_FLAGS, *SIM_CONFIGS[sim_cfg]]
    t0 = time.perf_counter()
    subprocess.run(cmd, check=True, capture_output=True, text=True)
    return out_dir, time.perf_counter() - t0


def read_simulated_config(run_dir: Path) -> tuple[dict[str, np.ndarray], int]:
    out: dict[str, np.ndarray] = {}
    fs_out = 44100
    for mic in range(1, 6):
        data, fs = sf.read(run_dir / f"M{mic}_from_S1.wav", always_2d=True)
        out[f"M{mic}"] = np.asarray(data[:, 0], dtype=float)
        fs_out = int(fs)
    return out, fs_out


def analyse_mics(rirs: dict[str, np.ndarray], fs: int, measured: bool) -> dict[str, dict]:
    res = {}
    for mic, ir in rirs.items():
        p = metrics.band_parameters(ir, fs, 1, OCTAVE_RANGE_HZ, measured=measured)
        p["arrival_s"] = metrics.direct_sound_arrival_s(ir, fs)
        p["level_db"] = metrics.level_db(ir)
        t20_1k = p["T20"][3] if len(p["T20"]) > 3 else 1.0
        tex = metrics.tail_texture_metrics(ir, fs, p["arrival_s"], t20_1k)
        p["tail_kurtosis"] = tex["kurtosis"]
        p["tail_ned"] = tex["ned"]
        res[mic] = p
    return res


def spatial_mean(per_mic: dict[str, dict], param: str) -> np.ndarray:
    return np.nanmean([p[param] for p in per_mic.values()], axis=0)


def mean_edc_1k_db(per_mic: dict[str, dict]) -> tuple[np.ndarray, np.ndarray]:
    length = min(len(p["edc_db"][3]) for p in per_mic.values())
    energy = np.mean([10.0 ** (np.asarray(p["edc_db"][3][:length]) / 10.0) for p in per_mic.values()], axis=0)
    fs = next(iter(per_mic.values()))["edc_sample_rate"]
    return 10.0 * np.log10(np.maximum(energy, 1e-30)), np.arange(length) / fs


def plot_sweep(config_ids: list[str], measured_all: dict, sim_all: dict, path: Path) -> None:
    fig, axes = plt.subplots(2, 2, figsize=(12.5, 8.0), layout="constrained")
    bands = np.array(OCTAVE_BANDS_HZ)
    closed_counts = [CONFIGS[c].num_closed for c in config_ids]

    # Panel 1: 1 kHz T20 vs number of closed (reflective) panels
    ax = axes[0, 0]
    m_t20_1k = [float(spatial_mean(measured_all[c], "T20")[3]) for c in config_ids]
    ax.plot(closed_counts, m_t20_1k, color=INK, linewidth=2.2, marker="o", label="Measured (Aalto Arni)")
    for sc in SIM_CONFIGS:
        s_t20_1k = [float(spatial_mean(sim_all[c][("calibrated", sc)], "T20")[3]) for c in config_ids]
        ax.plot(closed_counts, s_t20_1k, color=SIM_COLORS[sc], linewidth=2, marker="o", label=f"Seiche {sc} (calibrated)")
    s_init = [float(spatial_mean(sim_all[c][("initial", "hq")], "T20")[3]) for c in config_ids]
    ax.plot(closed_counts, s_init, color="#888888", linewidth=1.6, linestyle=":", marker="^", label="Seiche hq (Table II uncal.)")
    ax.set_title("1 kHz T20 across panel configurations (s)", loc="left", fontsize=11)
    ax.set_xlabel("Closed (reflective) panels out of 55")
    ax.set_ylabel("T20 (s)")
    ax.grid(True, color=GRID)

    # Panel 2: T20 vs frequency for dead (C00), asymmetric (C20, C35), and live (C55)
    ax = axes[0, 1]
    show = [c for c in ("C00_all_open", "C20_walls_open", "C35_ceil_open", "C55_all_closed") if c in config_ids]
    palette = ["#1b9e77", "#7570b3", "#e7298a", "#d95f02"]
    for col, cid in zip(palette, show):
        short = f"{CONFIGS[cid].num_closed} closed"
        m_v = spatial_mean(measured_all[cid], "T20")
        s_v = spatial_mean(sim_all[cid][("calibrated", "hq")], "T20")
        ax.plot(bands, m_v, color=col, linewidth=2, marker="o", linestyle="-", label=f"{short} meas")
        ax.plot(bands, s_v, color=col, linewidth=1.8, marker="s", linestyle="--", alpha=0.85, label=f"{short} Seiche")
    ax.set_xscale("log")
    ax.set_xticks(bands, [f"{b}" if b < 1000 else f"{b // 1000}k" for b in bands])
    ax.minorticks_off()
    ax.set_title("T20 by octave band (solid=meas, dashed=Seiche cal. hq)", loc="left", fontsize=11)
    ax.set_xlabel("Octave band (Hz)")
    ax.set_ylabel("T20 (s)")
    ax.grid(True, color=GRID)
    ax.legend(fontsize=7.5, ncol=2, frameon=False)

    # Panel 3: C80 at 1 kHz across configurations
    ax = axes[1, 0]
    m_c80_1k = [float(spatial_mean(measured_all[c], "C80")[3]) for c in config_ids]
    ax.plot(closed_counts, m_c80_1k, color=INK, linewidth=2.2, marker="o", label="Measured")
    for sc in SIM_CONFIGS:
        s_c80_1k = [float(spatial_mean(sim_all[c][("calibrated", sc)], "C80")[3]) for c in config_ids]
        ax.plot(closed_counts, s_c80_1k, color=SIM_COLORS[sc], linewidth=2, marker="o", label=f"Seiche {sc}")
    ax.set_title("1 kHz Clarity C80 across configurations (dB)", loc="left", fontsize=11)
    ax.set_xlabel("Closed (reflective) panels out of 55")
    ax.set_ylabel("C80 (dB)")
    ax.grid(True, color=GRID)

    # Panel 4: 1 kHz EDCs for held-out asymmetric configs (C20 walls open vs C35 ceiling open)
    ax = axes[1, 1]
    for col, cid in zip(("#7570b3", "#e7298a"), [c for c in ("C20_walls_open", "C35_ceil_open") if c in config_ids]):
        m_edc, m_t = mean_edc_1k_db(measured_all[cid])
        s_edc, s_t = mean_edc_1k_db(sim_all[cid][("calibrated", "hq")])
        ax.plot(m_t, m_edc, color=col, linewidth=2, linestyle="-", label=f"{cid} meas")
        ax.plot(s_t, s_edc, color=col, linewidth=1.8, linestyle="--", label=f"{cid} Seiche hq")
    ax.set_xlim(0.0, 1.4)
    ax.set_ylim(-60.0, 2.0)
    ax.set_title("1 kHz EDCs — held-out asymmetric wall vs ceiling configs", loc="left", fontsize=11)
    ax.set_xlabel("Time after direct sound (s)")
    ax.set_ylabel("EDC (dB)")
    ax.grid(True, color=GRID)
    ax.legend(fontsize=8, frameon=False)

    fig.suptitle("Aalto Arni Variable Acoustics Validation (55 panels, 5 omni mics, 2-endpoint calibrated + 4 held-out)",
                 x=0.01, ha="left", fontsize=12, color=INK)
    handles, labels = axes[0, 0].get_legend_handles_labels()
    fig.legend(handles, labels, loc="outside lower center", ncol=4, frameon=False, fontsize=9)
    fig.savefig(path, dpi=130)
    plt.close(fig)


def run_all_configs(config_ids: list[str], rerun: bool) -> dict:
    measured_all: dict[str, dict] = {}
    sim_all: dict[str, dict[tuple[str, str], dict]] = {}

    for cid in config_ids:
        m_rirs, m_fs = read_measured_config(cid)
        measured_all[cid] = analyse_mics(m_rirs, m_fs, measured=True)
        sim_all[cid] = {}
        for mat_set in MATERIAL_SETS:
            for sc in SIM_CONFIGS:
                run_dir, _ = render_config(cid, mat_set, sc, rerun)
                s_rirs, s_fs = read_simulated_config(run_dir)
                sim_all[cid][(mat_set, sc)] = analyse_mics(s_rirs, s_fs, measured=False)

    # Compute per-config JND errors over primary Table II bands (250 Hz – 4 kHz)
    summary_by_cfg: dict[str, dict] = {}
    for cid in config_ids:
        summary_by_cfg[cid] = {}
        m_pp = measured_all[cid]
        for mat_set in MATERIAL_SETS:
            for sc in SIM_CONFIGS:
                rk = f"{sc}, {mat_set}"
                s_pp = sim_all[cid][(mat_set, sc)]
                entry: dict[str, float] = {}
                for param in metrics.PARAMETERS:
                    jnd = metrics.error_in_jnd(param, spatial_mean(s_pp, param), spatial_mean(m_pp, param))
                    entry[param] = round(float(np.nanmean(np.abs(jnd[PRIMARY_BAND_SLICE]))), 2)
                    entry[f"{param}_all6"] = round(float(np.nanmean(np.abs(jnd))), 2)
                entry["meas_T20_1k_s"] = round(float(spatial_mean(m_pp, "T20")[3]), 3)
                entry["sim_T20_1k_s"] = round(float(spatial_mean(s_pp, "T20")[3]), 3)
                entry["meas_T20_mid_s"] = round(float(np.mean(spatial_mean(m_pp, "T20")[2:5])), 3)
                entry["sim_T20_mid_s"] = round(float(np.mean(spatial_mean(s_pp, "T20")[2:5])), 3)
                kurts = [p["tail_kurtosis"] for p in s_pp.values() if np.isfinite(p["tail_kurtosis"])]
                neds = [p["tail_ned"] for p in s_pp.values() if np.isfinite(p["tail_ned"])]
                entry["tail_kurtosis"] = round(float(np.median(kurts)), 2) if kurts else float("nan")
                entry["tail_ned"] = round(float(np.median(neds)), 3) if neds else float("nan")
                summary_by_cfg[cid][rk] = entry

    def aggregate_subset(subset_cids: list[str]) -> dict[str, dict]:
        out = {}
        for mat_set in MATERIAL_SETS:
            for sc in SIM_CONFIGS:
                rk = f"{sc}, {mat_set}"
                m_mid = np.array([summary_by_cfg[c][rk]["meas_T20_mid_s"] for c in subset_cids])
                s_mid = np.array([summary_by_cfg[c][rk]["sim_T20_mid_s"] for c in subset_cids])
                corr = float(np.corrcoef(m_mid, s_mid)[0, 1]) if len(subset_cids) >= 2 else float("nan")
                kurts = [summary_by_cfg[c][rk]["tail_kurtosis"] for c in subset_cids
                         if np.isfinite(summary_by_cfg[c][rk]["tail_kurtosis"])]
                neds = [summary_by_cfg[c][rk]["tail_ned"] for c in subset_cids
                        if np.isfinite(summary_by_cfg[c][rk]["tail_ned"])]
                out[rk] = {
                    **{p: round(float(np.mean([summary_by_cfg[c][rk][p] for c in subset_cids])), 2) for p in metrics.PARAMETERS},
                    "midband_t20_pearson_r": round(corr, 4),
                    "midband_t20_mae_s": round(float(np.mean(np.abs(s_mid - m_mid))), 3),
                    "tail_kurtosis": round(float(np.mean(kurts)), 2) if kurts else float("nan"),
                    "tail_ned": round(float(np.mean(neds)), 3) if neds else float("nan"),
                }
        return out

    held_out = [c for c in HELD_OUT_CONFIGS if c in config_ids]
    agg_all = aggregate_subset(config_ids)
    agg_held_out = aggregate_subset(held_out) if held_out else {}

    REPORTS_DIR.mkdir(parents=True, exist_ok=True)
    plot_sweep(config_ids, measured_all, sim_all, REPORTS_DIR / "arni-sweep.png")

    lines = [
        "# Seiche vs Measurement: Aalto University Variable Acoustics Room (Arni)",
        "",
        f"Generated {datetime.date.today().isoformat()} by `validation/arni_compare.py` from Seiche `{git_description()}`.",
        f"Measured data: {ARNI_CITATION}.",
        "",
        "## Setup",
        "",
        "- Room: 8.90 m × 6.30 m × 3.60 m (201.85 m³), watertight model with 55 variable acoustic panels "
        "(0.60 m × 2.40 m = 1.44 m² each; 35 wall + 20 ceiling), 1 omnidirectional source (`S1`) and 5 omni "
        "microphones (`M1`–`M5`) placed per `Arni_layout.jpg`.",
        "- Materials: Evaluated with both **calibrated** absorption (fitted via Eyring strictly to the two extreme "
        "endpoints `C55_all_closed` and `C00_all_open`, following Prawda et al. JASA 2022, leaving the 4 intermediate "
        "and asymmetric wall-vs-ceiling configurations 100% out-of-sample) and **initial** (uncalibrated Table II).",
        f"- SeicheCLI flags: `{' '.join(COMMON_FLAGS)}`; "
        + "; ".join(f"**{k}** adds `{' '.join(v)}`" for k, v in SIM_CONFIGS.items()) + ".",
        "- Primary JND summary is averaged over the 5 tabulated bands (250 Hz – 4 kHz), matching Prawda et al. (2022) "
        "(125 Hz lies below Arni's ~180 Hz Schroeder frequency and is not tabulated in Table II).",
        "",
        "## Configuration Sweep Summary (250 Hz – 4 kHz mean |error| in JND, `hq, calibrated`)",
        "",
        "| Config | Role | Closed/55 | Meas T20 @1k | Sim T20 @1k | T20 (JND) | T30 (JND) | EDT (JND) | C80 (JND) | D50 (JND) | Ts (JND) | Kurtosis | NED |",
        "|---|---|---|---|---|---|---|---|---|---|---|---|---|",
    ]
    for cid in config_ids:
        s = summary_by_cfg[cid]["hq, calibrated"]
        role = "held-out" if cid in HELD_OUT_CONFIGS else "cal. endpoint"
        k_str = f"{s['tail_kurtosis']:.2f}" if np.isfinite(s["tail_kurtosis"]) else "–"
        n_str = f"{s['tail_ned']:.2f}" if np.isfinite(s["tail_ned"]) else "–"
        lines.append(
            f"| {cid} | {role} | {CONFIGS[cid].num_closed} | {s['meas_T20_1k_s']:.2f} s | {s['sim_T20_1k_s']:.2f} s | "
            f"{s['T20']:.1f} | {s['T30']:.1f} | {s['EDT']:.1f} | {s['C80']:.1f} | {s['D50']:.1f} | {s['Ts']:.1f} | "
            f"{k_str} | {n_str} |"
        )

    if agg_held_out:
        lines += [
            "",
            "## Out-of-Sample Held-Out Scorecard (`C20_walls_open`, `C27_half`, `C35_ceil_open`, `C47_mostly_closed`)",
            "",
            "| Run | T20 (JND) | T30 (JND) | EDT (JND) | C80 (JND) | D50 (JND) | Ts (JND) | Midband T20 r | Midband T20 MAE | Kurtosis | NED |",
            "|---|---|---|---|---|---|---|---|---|---|---|",
        ]
        for rk, a in agg_held_out.items():
            lines.append(
                f"| {rk} | {a['T20']:.1f} | {a['T30']:.1f} | {a['EDT']:.1f} | {a['C80']:.1f} | "
                f"{a['D50']:.1f} | {a['Ts']:.1f} | {a['midband_t20_pearson_r']:.4f} | {a['midband_t20_mae_s']:.3f} s | "
                f"{a['tail_kurtosis']:.2f} | {a['tail_ned']:.2f} |"
            )

    lines += [
        "",
        "## All-6-Configuration Aggregate",
        "",
        "| Run | T20 (JND) | T30 (JND) | EDT (JND) | C80 (JND) | D50 (JND) | Ts (JND) | Midband T20 r | Midband T20 MAE | Kurtosis | NED |",
        "|---|---|---|---|---|---|---|---|---|---|---|",
    ]
    for rk, a in agg_all.items():
        lines.append(
            f"| {rk} | {a['T20']:.1f} | {a['T30']:.1f} | {a['EDT']:.1f} | {a['C80']:.1f} | "
            f"{a['D50']:.1f} | {a['Ts']:.1f} | {a['midband_t20_pearson_r']:.4f} | {a['midband_t20_mae_s']:.3f} s | "
            f"{a['tail_kurtosis']:.2f} | {a['tail_ned']:.2f} |"
        )

    lines += [
        "",
        "## Per-Band T20 (s) — Measured vs Seiche `hq, calibrated`",
        "",
        "| Config | Source | " + " | ".join(f"{b} Hz" for b in OCTAVE_BANDS_HZ) + " |",
        "|---|---|" + "---|" * len(OCTAVE_BANDS_HZ),
    ]
    for cid in config_ids:
        mv = spatial_mean(measured_all[cid], "T20")
        sv = spatial_mean(sim_all[cid][("calibrated", "hq")], "T20")
        lines.append(f"| {cid} | Measured | " + " | ".join(f"{v:.2f}" for v in mv) + " |")
        lines.append(f"| {cid} | Seiche hq (cal.) | " + " | ".join(f"{v:.2f}" for v in sv) + " |")

    lines += ["", "## Figures", "", "![Arni sweep](arni-sweep.png)", ""]
    (REPORTS_DIR / "arni.md").write_text("\n".join(lines), encoding="utf-8")

    payload = {
        "dataset": "Aalto Arni",
        "seiche": git_description(),
        "flags": COMMON_FLAGS,
        "sim_configs": SIM_CONFIGS,
        "held_out_configs": held_out,
        "configs": summary_by_cfg,
        "aggregate_held_out": agg_held_out,
        "aggregate": agg_all,
    }
    (REPORTS_DIR / "arni-results.json").write_text(json.dumps(payload, indent=2) + "\n", encoding="utf-8")
    print(f"Aalto Arni report written to {REPORTS_DIR / 'arni.md'}")
    for label, block in (("held-out (4 unseen)", agg_held_out), ("all 6", agg_all)):
        if not block:
            continue
        print(f"  [{label}]")
        for rk, a in block.items():
            print(f"    {rk:20s} T20={a['T20']:.1f} JND  T30={a['T30']:.1f} JND  EDT={a['EDT']:.1f} JND  "
                  f"C80={a['C80']:.1f} JND  r={a['midband_t20_pearson_r']:.4f}  MAE={a['midband_t20_mae_s']:.3f}s")
    return payload


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--configs", nargs="+", default=list(CONFIGS), choices=list(CONFIGS))
    parser.add_argument("--rerun", action="store_true", help="re-render existing runs")
    args = parser.parse_args()
    run_all_configs(args.configs, args.rerun)


if __name__ == "__main__":
    main()
