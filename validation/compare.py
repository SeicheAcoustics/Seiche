"""Render a prepared BRAS scene with SeicheCLI and compare it with the measured responses.

    uv run --project validation python -I validation/compare.py --scene CR2 [--rerun]

Needs validation/generated/<scene>/ from bras/prepare.py and build/release/SeicheCLI.
Writes validation/reports/<scene>.md, <scene>-results.json and <scene>-*.png.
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

import h5py
import matplotlib

matplotlib.use("Agg")
import matplotlib.pyplot as plt  # noqa: E402
import numpy as np  # noqa: E402
import soundfile  # noqa: E402

sys.path.insert(0, str(Path(__file__).resolve().parent))  # run with -I, which drops the script dir
sys.path.insert(0, str(Path(__file__).resolve().parent / "bras"))
import metrics  # noqa: E402
from scenes import (  # noqa: E402
    BRAS_CITATION,
    OCTAVE_BANDS_HZ,
    REPO_DIR,
    REPORTS_DIR,
    SCENES,
    SEICHE_CLI,
    dodecahedron_sofa,
    find_one,
    generated_scene_dir,
    verify_scene_physics_parity,
)

COMMON_FLAGS = ["--method", "ray", "--receiver", "omni", "--mesh-simplification", "off",
                "--seed", "1", "--air-absorption", "on"]
CONFIGS = {
    "default": ["--max-order", "3", "--n-rays", "10000"],
    "hq": ["--max-order", "6", "--n-rays", "200000"],
}
MATERIAL_ESTIMATES = ("fitted", "initial")
OCTAVE_RANGE_HZ = (OCTAVE_BANDS_HZ[0], OCTAVE_BANDS_HZ[-1])
THIRD_OCTAVE_RANGE_HZ = (100, 5000)

#: Analysis gate: our analysis of the measured responses vs the BRAS (ITA toolbox) values.
#: C80/D50 are gated from 315 Hz: below it, filter conventions differ (see metrics.FILTER_ORDER).
ANALYSIS_GATE = {"T20": (0.05, "relative", 125), "EDT": (0.10, "relative", 125),
                 "C80": (1.0, "absolute", 315), "D50": (0.05, "absolute", 315)}
#: Geometry gate: direct-sound arrival, simulated vs measured. The dodecahedron is ~0.3 m across,
#: so its nearest driver leads its centre by up to ~0.4 ms; 1 ms (34 cm) still catches axis or
#: origin errors, which shift arrivals by many milliseconds.
ARRIVAL_GATE_S = 0.001
PUBLISHED_BAND_FIX = {155.0: 160.0, 6350.0: 6300.0}  # BRAS labels 160/6300 Hz as 155/6350

INK = "#191919"
INK_SECONDARY = "#666666"
GRID = "#e5e5e5"
SPREAD = "#d9d9d9"
CONFIG_COLORS = {"default": "#257de0", "hq": "#f47230"}  # validated: dataviz validate_palette.js
ESTIMATE_DASHES = {"fitted": "-", "initial": "--"}
PARAMETER_UNITS = {"T20": "s", "T30": "s", "EDT": "s", "C50": "dB", "C80": "dB", "D50": "", "Ts": "s"}
PLOTTED_PARAMETERS = ("T20", "T30", "EDT", "C80", "D50", "Ts")
DECAY_FLOOR_DB = -60


def speed_of_sound(temperature_c: float) -> float:
    return 331.3 * np.sqrt(1 + temperature_c / 273.15)


def read_measured(scene_id: str) -> tuple[dict, int]:
    """{"LSn MPm": impulse response} for the dodecahedron measurements."""
    with h5py.File(dodecahedron_sofa(scene_id), "r") as f:
        ir = f["Data.IR"][()][0]
        sample_rate = int(f["Data.SamplingRate"][()][0])
        emitter_ids = [int(v) for v in np.ravel(f["EmitterID"][()])]
        receiver_ids = [int(v) for v in np.ravel(f["ReceiverID"][()])]
    return ({f"LS{e} MP{r}": ir[ri, ei] for ri, r in enumerate(receiver_ids)
             for ei, e in enumerate(emitter_ids)}, sample_rate)


def cli_climate_flags(scene_id: str) -> list[str]:
    """Pass room temperature & humidity to SeicheCLI once supported by the binary."""
    help_out = subprocess.run([str(SEICHE_CLI), "--help"], capture_output=True, text=True)
    flags = []
    scene = SCENES[scene_id]
    if "--temperature" in help_out.stdout:
        flags += ["--temperature", f"{scene.temperature_c}"]
    if "--humidity" in help_out.stdout:
        flags += ["--humidity", f"{scene.humidity_percent}"]
    return flags


def render(scene_id: str, estimate: str, config: str, rerun: bool) -> tuple[Path, float | None, dict]:
    scene_dir = generated_scene_dir(scene_id)
    room_path = scene_dir / f"{scene_id}_{estimate}.room"
    active_flags = [*COMMON_FLAGS, *cli_climate_flags(scene_id)]
    parity = verify_scene_physics_parity(scene_id, room_path, estimate, active_flags)
    out_dir = scene_dir / "runs" / f"{estimate}-{config}"
    if out_dir.exists() and not rerun:
        return out_dir, None, parity
    shutil.rmtree(out_dir, ignore_errors=True)
    command = [str(SEICHE_CLI), "--project", str(room_path),
               "--output", str(out_dir), *active_flags, *CONFIGS[config]]
    started = time.perf_counter()
    subprocess.run(command, check=True, capture_output=True, text=True)
    return out_dir, time.perf_counter() - started, parity


def analyse_pairs(responses: dict, sample_rate_by_pair: dict, measured: bool) -> dict:
    out = {}
    for pair, ir in responses.items():
        fs = sample_rate_by_pair[pair]
        params = metrics.band_parameters(ir, fs, 1, OCTAVE_RANGE_HZ, measured=measured)
        params["arrival_s"] = metrics.direct_sound_arrival_s(ir, fs)
        params["level_db"] = metrics.level_db(ir)
        params["length_s"] = len(ir) / fs
        params["spectrum_rel_1k_db"] = metrics.spectral_profile_rel_1k_db(ir, fs)
        t20_1k = params["T20"][3] if len(params["T20"]) > 3 else 1.2
        texture = metrics.tail_texture_metrics(ir, fs, params["arrival_s"], t20_1k)
        params["tail_kurtosis"] = texture["kurtosis"]
        params["tail_ned"] = texture["ned"]
        out[pair] = params
    return out


def read_simulated(run_dir: Path, pairs: list[str]) -> tuple[dict, dict]:
    responses, rates = {}, {}
    for pair in pairs:
        source, mic = pair.split()
        data, fs = soundfile.read(run_dir / f"{mic}_from_{source}.wav")
        responses[pair], rates[pair] = data[:, 0], fs
    return responses, rates


def spatial_mean(per_pair: dict, parameter: str) -> np.ndarray:
    return np.nanmean([p[parameter] for p in per_pair.values()], axis=0)


def mean_edc_db(per_pair: dict) -> tuple[np.ndarray, np.ndarray]:
    """Spatially averaged EDC per band (mean of normalised energy), in dB, and its time axis.

    Lundeby leaves NaN after each measured response's noise truncation point; the mean is only
    defined (not NaN) while every pair still has data, so a few long tails can't steer it.
    """
    length = min(len(p["edc_db"][0]) for p in per_pair.values())
    energy = np.mean([10 ** (np.asarray(p["edc_db"])[:, :length] / 10) for p in per_pair.values()], axis=0)
    fs = next(iter(per_pair.values()))["edc_sample_rate"]
    return 10 * np.log10(np.maximum(energy, 1e-30)), np.arange(length) / fs


def analysis_gate(scene_id: str, measured: dict, sample_rate: int) -> list[dict]:
    third_octave = [metrics.band_parameters(ir, sample_rate, 3, THIRD_OCTAVE_RANGE_HZ, measured=True)
                    for ir in measured.values()]
    bands = np.array(third_octave[0]["bands_hz"])
    data_dir = find_one("4 Additional data/Room acoustic parameters/data")
    rows = []
    for parameter, (tolerance, kind, from_hz) in ANALYSIS_GATE.items():
        ref_path = data_dir / f"Evaluation_{scene_id}_{parameter}.txt"
        if not ref_path.exists():
            continue
        lines = ref_path.read_text().split()
        published_bands = [PUBLISHED_BAND_FIX.get(float(v), float(v)) for v in lines[0].split(",")]
        published = dict(zip(published_bands, (float(v) for v in lines[1].split(",")), strict=True))
        ours = np.nanmean([p[parameter] for p in third_octave], axis=0)
        reference = np.array([published[b] / (100 if parameter == "D50" else 1) for b in bands])
        error = (ours - reference) / reference if kind == "relative" else ours - reference
        gated = bands >= from_hz
        worst = int(np.argmax(np.where(gated, np.abs(error), -1)))
        rows.append({
            "parameter": parameter, "tolerance": tolerance, "kind": kind, "from_hz": from_hz,
            "worst_band_hz": float(bands[worst]), "worst_error": float(error[worst]),
            "passed": bool(np.all(np.abs(error[gated]) <= tolerance)),
            "below_gate_worst_error": float(np.max(np.abs(error[~gated]))) if np.any(~gated) else None,
        })
    return rows


def git_description() -> str:
    commit = subprocess.run(["git", "rev-parse", "--short", "HEAD"], cwd=REPO_DIR,
                            capture_output=True, text=True).stdout.strip()
    dirty = subprocess.run(["git", "status", "--porcelain", "--", "src"], cwd=REPO_DIR,
                           capture_output=True, text=True).stdout.strip()
    return f"{commit}{' + uncommitted src changes' if dirty else ''}"


def finish_figure(fig, axes, title: str, path: Path) -> None:
    """Title above the panels, shared legend below them (constrained layout keeps them apart)."""
    fig.suptitle(title, x=0.01, ha="left", fontsize=12, color=INK)
    handles, labels = axes[0, 0].get_legend_handles_labels()
    fig.legend(handles, labels, loc="outside lower center", ncol=3, frameon=False, fontsize=9)
    fig.savefig(path, dpi=130)


def plot_parameters(scene_id: str, measured: dict, runs: dict, path: Path) -> None:
    bands = np.array(OCTAVE_BANDS_HZ)
    fig, axes = plt.subplots(2, 3, figsize=(13, 7.6), sharex=True, layout="constrained")
    for ax, parameter in zip(axes.flat, PLOTTED_PARAMETERS, strict=True):
        values = np.array([p[parameter] for p in measured.values()])
        ax.fill_between(bands, np.nanmin(values, axis=0), np.nanmax(values, axis=0), color=SPREAD,
                        linewidth=0, label="Measured, range over pairs")
        ax.plot(bands, np.nanmean(values, axis=0), color=INK, linewidth=2, marker="o", markersize=5,
                label="Measured, mean")
        for (estimate, config), per_pair in runs.items():
            ax.plot(bands, spatial_mean(per_pair, parameter), color=CONFIG_COLORS[config],
                    linestyle=ESTIMATE_DASHES[estimate], linewidth=2, marker="o", markersize=4,
                    label=f"Seiche {config}, {estimate} materials")
        unit = PARAMETER_UNITS[parameter]
        ax.set_title(f"{parameter}" + (f" ({unit})" if unit else ""), loc="left", fontsize=11, color=INK)
        ax.set_xscale("log")
        ax.set_xticks(bands, [f"{b:g}" if b < 1000 else f"{b // 1000:g}k" for b in bands])
        ax.minorticks_off()
        ax.grid(True, color=GRID, linewidth=0.8)
        ax.tick_params(colors=INK_SECONDARY, labelsize=9)
        for spine in ax.spines.values():
            spine.set_color(GRID)
    for ax in axes[1]:
        ax.set_xlabel("Octave band (Hz)", color=INK_SECONDARY, fontsize=9)
    finish_figure(fig, axes, f"{SCENES[scene_id].name}: spatial mean over {len(measured)} source/microphone pairs",
                  path)
    plt.close(fig)


def plot_decays(scene_id: str, measured: dict, runs: dict, path: Path) -> None:
    measured_edc, measured_t = mean_edc_db(measured)
    # Time axis: up to where the measured decay reaches the bottom of the plot, plus a margin.
    above_floor = np.isfinite(measured_edc) & (measured_edc > DECAY_FLOOR_DB)
    time_limit_s = np.ceil(measured_t[np.nonzero(above_floor.any(axis=0))[0][-1]] * 1.15 / 0.5) * 0.5
    fig, axes = plt.subplots(2, 3, figsize=(13, 7.6), sharex=True, sharey=True, layout="constrained")
    for band, ax in enumerate(axes.flat):
        ax.plot(measured_t, measured_edc[band], color=INK, linewidth=2, label="Measured")
        for (estimate, config), per_pair in runs.items():
            if estimate != "fitted":
                continue
            edc, t = mean_edc_db(per_pair)
            ax.plot(t, edc[band], color=CONFIG_COLORS[config], linewidth=2,
                    label=f"Seiche {config}, fitted materials")
        ax.set_title(f"{OCTAVE_BANDS_HZ[band]:g} Hz", loc="left", fontsize=11, color=INK)
        ax.set_ylim(DECAY_FLOOR_DB, 2)
        ax.set_xlim(0, time_limit_s)
        ax.grid(True, color=GRID, linewidth=0.8)
        ax.tick_params(colors=INK_SECONDARY, labelsize=9)
        for spine in ax.spines.values():
            spine.set_color(GRID)
    for ax in axes[1]:
        ax.set_xlabel("Time after direct sound (s)", color=INK_SECONDARY, fontsize=9)
    for ax in axes[:, 0]:
        ax.set_ylabel("Energy decay (dB)", color=INK_SECONDARY, fontsize=9)
    finish_figure(fig, axes, f"{SCENES[scene_id].name}: energy decay curves, spatial mean", path)
    plt.close(fig)


def fmt(value: float, parameter: str) -> str:
    if not np.isfinite(value):
        return "–"
    return f"{value:.2f}" if parameter in ("D50", "C50", "C80") else f"{value:.2f}" if value >= 0.1 else f"{value:.3f}"


def write_report(scene_id: str, manifest: dict, gate_rows: list, arrivals: list, measured: dict,
                 runs: dict, runtimes: dict, path: Path) -> dict:
    scene = SCENES[scene_id]
    geometry = manifest["geometry"]
    lines = [
        f"# Seiche vs measurement: BRAS {scene.name}",
        "",
        f"Generated {datetime.date.today().isoformat()} by `validation/compare.py` from Seiche "
        f"{git_description()}.",
        f"Measured data: {BRAS_CITATION}. Figures and tables are derived from it under the same licence.",
        "",
        "## Setup",
        "",
        f"- Room: {scene.name}; model volume {geometry['volume_m3']} m³ "
        f"(documented {geometry['documented_volume_m3']} m³), {geometry['triangle_count']} triangles, "
        f"{geometry['seiche_surface_count']} Seiche surfaces, {geometry['boundary_edge_count']} open edges."
        + (f" {scene.model_note}" if scene.model_note else ""),
        f"- Measurements: RWTH dodecahedron (omnidirectional) and B&K 4134 microphone, "
        f"{len(measured)} source/microphone pairs, {scene.temperature_c} °C / {scene.humidity_percent} % RH.",
        f"- Materials: BRAS third-octave data reduced to Seiche's octave bands; "
        f"{manifest['material_conversion']}.",
        f"- SeicheCLI flags for every run: `{' '.join([*COMMON_FLAGS, *cli_climate_flags(scene_id)])}`; "
        + "; ".join(f"**{c}** adds `{' '.join(f)}`" for c, f in CONFIGS.items()) + ".",
        f"- Physics parity verified: 100% OBJ `usemtl` → Seiche surface triangle/area match, "
        f"exact BRAS 6-band surface absorption & per-material scattering, and ISO 9613-1 air absorption "
        f"at {scene.temperature_c} °C / {scene.humidity_percent} % RH.",
        "- Analysis: `validation/metrics.py` (pyfar 6th-order octave filters, pyrato EDC; Lundeby "
        "compensation for the measured responses). Errors are on the spatial mean over all pairs; "
        "JND per ISO 3382-1 (T20/T30/EDT 5 %, C50/C80 1 dB, D50 0.05, Ts 10 ms).",
        "",
        "## Gates",
        "",
    ]
    if gate_rows:
        lines += [
            "**Analysis code vs BRAS published values** (our analysis of the measured responses, third octaves, "
            "against the ITA-toolbox spatial means BRAS publishes):",
            "",
            "| Parameter | Tolerance | From | Worst band | Error | Pass | Worst below gate band |",
            "|---|---|---|---|---|---|---|",
        ]
        for row in gate_rows:
            unit = "%" if row["kind"] == "relative" else ""
            scale = 100 if row["kind"] == "relative" else 1
            below = row["below_gate_worst_error"]
            lines.append(
                f"| {row['parameter']} | {row['tolerance'] * scale:g}{unit} | {row['from_hz']:g} Hz | "
                f"{row['worst_band_hz']:g} Hz | {row['worst_error'] * scale:+.2f}{unit} | "
                f"{'yes' if row['passed'] else '**no**'} | "
                f"{'–' if below is None else f'{below * scale:.2f}{unit}'} |")
    else:
        lines.append(
            f"*BRAS does not publish ITA-toolbox reference parameter tables for {scene_id} "
            "(analysis code is gated on CR2–CR4).*")
    worst_arrival = max(abs(a["simulated_minus_measured_ms"]) for a in arrivals)
    lines += [
        "",
        f"**Direct-sound arrival**, simulated minus measured (gate {ARRIVAL_GATE_S * 1e3:g} ms): worst "
        f"{worst_arrival:.2f} ms, {'pass' if worst_arrival <= ARRIVAL_GATE_S * 1e3 else '**fail**'}.",
        "",
        "| Pair | Distance (m) | Geometric (ms) | Measured − geometric (ms) | Simulated − measured (ms) |",
        "|---|---|---|---|---|",
    ]
    lines += [f"| {a['pair']} | {a['distance_m']:.2f} | {a['geometric_ms']:.2f} | "
              f"{a['measured_minus_geometric_ms']:+.2f} | {a['simulated_minus_measured_ms']:+.2f} |"
              for a in arrivals]

    summary = {}
    lines += ["", "## Summary: mean |error| over the six octave bands, in JND", "",
              "| Run | Render time | " + " | ".join(metrics.PARAMETERS) + " |",
              "|---|---|" + "---|" * len(metrics.PARAMETERS)]
    for (estimate, config), per_pair in runs.items():
        run = f"{config}, {estimate}"
        summary[run] = {}
        cells = []
        for parameter in metrics.PARAMETERS:
            jnd = metrics.error_in_jnd(parameter, spatial_mean(per_pair, parameter),
                                       spatial_mean(measured, parameter))
            summary[run][parameter] = float(np.nanmean(np.abs(jnd)))
            cells.append(f"{summary[run][parameter]:.1f}")
        seconds = runtimes.get((estimate, config))
        lines.append(f"| {run} | {'cached' if seconds is None else f'{seconds:.1f} s'} | " + " | ".join(cells) + " |")

    lines += ["", "## Per band", "",
              "Values are spatial means; simulated rows show the error in JND in brackets.", ""]
    band_header = " | ".join(f"{b:g} Hz" for b in OCTAVE_BANDS_HZ)
    for parameter in metrics.PARAMETERS:
        unit = PARAMETER_UNITS[parameter]
        lines += [f"**{parameter}**" + (f" ({unit})" if unit else ""), "",
                  f"| Run | {band_header} |", "|---|" + "---|" * len(OCTAVE_BANDS_HZ)]
        reference = spatial_mean(measured, parameter)
        lines.append("| Measured | " + " | ".join(fmt(v, parameter) for v in reference) + " |")
        for (estimate, config), per_pair in runs.items():
            simulated = spatial_mean(per_pair, parameter)
            jnd = metrics.error_in_jnd(parameter, simulated, reference)
            lines.append(f"| {config}, {estimate} | " + " | ".join(
                f"{fmt(v, parameter)} ({j:+.1f})" if np.isfinite(j) else "–" for v, j in zip(simulated, jnd)) + " |")
        lines.append("")

    lines += ["## Relative level between positions", "",
              "Each pair's broadband level relative to the mean over pairs (SeicheCLI applies one gain to all "
              "pairs of a run, so relative levels survive). RMS difference, simulated vs measured:", ""]
    measured_levels = np.array([p["level_db"] for p in measured.values()])
    for (estimate, config), per_pair in runs.items():
        simulated_levels = np.array([per_pair[k]["level_db"] for k in measured])
        difference = (simulated_levels - simulated_levels.mean()) - (measured_levels - measured_levels.mean())
        lines.append(f"- {config}, {estimate}: {np.sqrt(np.mean(difference ** 2)):.2f} dB "
                     f"(worst {np.max(np.abs(difference)):.2f} dB)")
        summary[f"{config}, {estimate}"]["relative_level_rms_db"] = float(np.sqrt(np.mean(difference ** 2)))
    lengths = {f"{c}, {e}": float(np.mean([p["length_s"] for p in pp.values()])) for (e, c), pp in runs.items()}
    lines += ["", "## Simulated response length", "",
              "Mean simulated impulse-response length against the measured T30 (spatial mean, 1 kHz): "
              f"{spatial_mean(measured, 'T30')[3]:.2f} s.", ""]
    lines += [f"- {run}: {length:.2f} s" for run, length in lengths.items()]

    # Full audible octave-band spectral balance (63 Hz - 16 kHz relative to 1 kHz)
    spec_bands = [str(b) for b in metrics.FULL_SPECTRUM_BANDS_HZ]
    meas_spec = np.array([[p["spectrum_rel_1k_db"][b] for b in spec_bands] for p in measured.values()]).mean(axis=0)
    lines += ["", "## Spectral balance (63 Hz – 16 kHz relative to 1 kHz, dB)", "",
              "| Run | " + " | ".join(f"{b} Hz" for b in spec_bands) + " | RMS err (63–16k) |",
              "|---|" + "---|" * (len(spec_bands) + 1),
              "| Measured | " + " | ".join(f"{v:+.1f}" for v in meas_spec) + " | – |"]
    for (estimate, config), per_pair in runs.items():
        run_key = f"{config}, {estimate}"
        sim_spec = np.array([[p["spectrum_rel_1k_db"][b] for b in spec_bands] for p in per_pair.values()]).mean(axis=0)
        rms_full = float(np.sqrt(np.mean((sim_spec - meas_spec) ** 2)))
        rms_mid = float(np.sqrt(np.mean((sim_spec[1:7] - meas_spec[1:7]) ** 2)))
        summary[run_key]["spectral_rms_63_16k_db"] = round(rms_full, 3)
        summary[run_key]["spectral_rms_125_4k_db"] = round(rms_mid, 3)
        lines.append(f"| {run_key} | " + " | ".join(f"{v:+.1f}" for v in sim_spec) + f" | {rms_full:.2f} dB |")

    # Late-tail texture (Gaussianity kurtosis & Normalized Echo Density) and T30/T20 completeness
    meas_kurt = float(np.nanmedian([p["tail_kurtosis"] for p in measured.values()]))
    meas_ned = float(np.nanmedian([p["tail_ned"] for p in measured.values()]))
    meas_t30_t20 = float(spatial_mean(measured, "T30")[3] / spatial_mean(measured, "T20")[3])
    lines += ["", "## Perceptual tail quality & decay completeness", "",
              "| Run | Median tail kurtosis (Gaussian=3.0) | Median NED (Gaussian=1.0) | T30 / T20 @ 1 kHz |",
              "|---|---|---|---|",
              f"| Measured | {meas_kurt:.2f} | {meas_ned:.2f} | {meas_t30_t20:.2f} |"]
    for (estimate, config), per_pair in runs.items():
        run_key = f"{config}, {estimate}"
        skurt = float(np.nanmedian([p["tail_kurtosis"] for p in per_pair.values()]))
        sned = float(np.nanmedian([p["tail_ned"] for p in per_pair.values()]))
        st30_t20 = float(spatial_mean(per_pair, "T30")[3] / spatial_mean(per_pair, "T20")[3])
        summary[run_key]["tail_kurtosis"] = round(skurt, 2)
        summary[run_key]["tail_ned"] = round(sned, 3)
        summary[run_key]["t30_over_t20_1k"] = round(st30_t20, 3)
        lines.append(f"| {run_key} | {skurt:.2f} | {sned:.2f} | {st30_t20:.2f} |")

    # Order / ray-count convergence: hq vs default
    lines += ["", "## Order & ray-count convergence (`hq` minus `default`, mean |diff| in JND)", ""]
    for estimate in MATERIAL_ESTIMATES:
        d_pp = runs[(estimate, "default")]
        h_pp = runs[(estimate, "hq")]
        drifts = {}
        for parameter in ("T20", "EDT", "C80", "D50", "Ts"):
            jnd = metrics.error_in_jnd(parameter, spatial_mean(h_pp, parameter), spatial_mean(d_pp, parameter))
            drifts[parameter] = round(float(np.nanmean(np.abs(jnd))), 2)
        summary[f"hq, {estimate}"]["drift_vs_default_jnd"] = drifts
        lines.append(f"- {estimate}: " + ", ".join(f"{k} {v:.2f} JND" for k, v in drifts.items()))

    lines += ["", "## Figures", "",
              f"![Parameters per octave band]({scene_id}-parameters.png)", "",
              f"![Energy decay curves]({scene_id}-decays.png)", ""]
    path.write_text("\n".join(lines), encoding="utf-8")
    return summary


def run_scene(scene_id: str, rerun: bool) -> dict:
    scene_dir = generated_scene_dir(scene_id)
    manifest = json.loads((scene_dir / "manifest.json").read_text(encoding="utf-8"))

    measured_ir, measured_fs = read_measured(scene_id)
    pairs = list(measured_ir)
    measured = analyse_pairs(measured_ir, dict.fromkeys(pairs, measured_fs), measured=True)
    gate_rows = analysis_gate(scene_id, measured_ir, measured_fs)

    runs, runtimes, parities = {}, {}, {}
    for estimate in MATERIAL_ESTIMATES:
        for config in CONFIGS:
            run_dir, seconds, parity = render(scene_id, estimate, config, rerun)
            runtimes[(estimate, config)] = seconds
            parities[estimate] = parity
            responses, rates = read_simulated(run_dir, pairs)
            runs[(estimate, config)] = analyse_pairs(responses, rates, measured=False)

    c = speed_of_sound(SCENES[scene_id].temperature_c)
    reference_run = runs[("fitted", "hq")]
    arrivals = []
    for pair in pairs:
        source, mic = pair.split()
        distance = float(np.linalg.norm(np.subtract(manifest["sources"][source], manifest["listeners"][mic])))
        arrivals.append({
            "pair": pair, "distance_m": distance, "geometric_ms": 1e3 * distance / c,
            "measured_minus_geometric_ms": 1e3 * (measured[pair]["arrival_s"] - distance / c),
            "simulated_minus_measured_ms": 1e3 * (reference_run[pair]["arrival_s"] - measured[pair]["arrival_s"]),
        })

    REPORTS_DIR.mkdir(exist_ok=True)
    plot_parameters(scene_id, measured, runs, REPORTS_DIR / f"{scene_id}-parameters.png")
    plot_decays(scene_id, measured, runs, REPORTS_DIR / f"{scene_id}-decays.png")
    summary = write_report(scene_id, manifest, gate_rows, arrivals, measured, runs, runtimes,
                           REPORTS_DIR / f"{scene_id}.md")

    def strip(per_pair: dict) -> dict:
        return {pair: {k: v for k, v in p.items() if k not in ("edc_db", "edc_sample_rate")}
                for pair, p in per_pair.items()}
    results = {
        "scene": scene_id, "seiche": git_description(),
        "flags": [*COMMON_FLAGS, *cli_climate_flags(scene_id)], "configs": CONFIGS,
        "physics_parity": parities,
        "analysis_gate": gate_rows, "arrivals": arrivals, "summary_mean_abs_jnd": summary,
        "measured": strip(measured),
        "simulated": {f"{c}, {e}": strip(pp) for (e, c), pp in runs.items()},
    }
    (REPORTS_DIR / f"{scene_id}-results.json").write_text(json.dumps(results, indent=1) + "\n", encoding="utf-8")
    print(f"{scene_id}: report written to {REPORTS_DIR / f'{scene_id}.md'}")
    for run, values in summary.items():
        scalars = {k: v for k, v in values.items() if isinstance(v, (int, float))}
        print(f"  {run:16s} " + "  ".join(f"{k} {v:.2f}" for k, v in scalars.items()))
    return results


def write_tier2_summary(all_results: dict[str, dict]) -> None:
    scene_list = ", ".join(sorted(all_results))
    lines = [
        f"# Tier 2: BRAS Omnidirectional Room Acoustics Summary ({scene_list})",
        "",
        f"Generated {datetime.date.today().isoformat()} from Seiche `{git_description()}`.",
        "",
        "## Primary Scorecard (`hq, fitted` and `default, fitted`)",
        "",
        "| Scene | Config | T20 (JND) | T30 (JND) | EDT (JND) | C80 (JND) | D50 (JND) | Ts (JND) | Rel. Level (dB) | Spec. RMS 63–16k (dB) | Tail Kurtosis | Tail NED | T30/T20 @1k |",
        "|---|---|---|---|---|---|---|---|---|---|---|---|---|",
    ]
    agg = {}
    for scene_id, res in all_results.items():
        agg[scene_id] = res["summary_mean_abs_jnd"]
        for run_key in ("default, fitted", "hq, fitted"):
            s = res["summary_mean_abs_jnd"][run_key]
            lines.append(
                f"| {scene_id} | {run_key.split(',')[0]} | {s['T20']:.1f} | {s['T30']:.1f} | {s['EDT']:.1f} | "
                f"{s['C80']:.1f} | {s['D50']:.1f} | {s['Ts']:.1f} | {s['relative_level_rms_db']:.2f} | "
                f"{s['spectral_rms_63_16k_db']:.2f} | {s['tail_kurtosis']:.2f} | {s['tail_ned']:.2f} | "
                f"{s['t30_over_t20_1k']:.2f} |"
            )

    (REPORTS_DIR / "tier2-summary.md").write_text("\n".join(lines) + "\n", encoding="utf-8")
    (REPORTS_DIR / "tier2-summary.json").write_text(
        json.dumps({"seiche": git_description(), "scenes": agg}, indent=2) + "\n", encoding="utf-8"
    )
    print(f"Tier 2 summary written to {REPORTS_DIR / 'tier2-summary.md'}")


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--scene", required=True, choices=[*sorted(SCENES), "all"])
    parser.add_argument("--rerun", action="store_true", help="re-render runs that already exist")
    args = parser.parse_args()
    if args.scene == "all":
        all_res = {sid: run_scene(sid, args.rerun) for sid in sorted(SCENES)}
        write_tier2_summary(all_res)
    else:
        run_scene(args.scene, args.rerun)


if __name__ == "__main__":
    main()
