"""Unified 3-Tier Validation Runner for Seiche (Analytical + BRAS Omni RIR + BRAS Binaural & Auralizations).

    uv run --project validation python -I validation/run_all.py [--rerun] [--save-baseline]
"""

from __future__ import annotations

import argparse
import datetime
import json
import shutil
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
sys.path.insert(0, str(Path(__file__).resolve().parent / "bras"))
import arni_compare  # noqa: E402
import binaural  # noqa: E402
import compare  # noqa: E402
import tier1_analytical  # noqa: E402
from scenes import REPORTS_DIR, SCENES  # noqa: E402


def build_master_summary() -> dict:
    t1 = json.loads((REPORTS_DIR / "tier1-results.json").read_text(encoding="utf-8"))
    t2 = json.loads((REPORTS_DIR / "tier2-summary.json").read_text(encoding="utf-8"))
    t3 = json.loads((REPORTS_DIR / "tier3-summary.json").read_text(encoding="utf-8"))
    arni_path = REPORTS_DIR / "arni-results.json"
    arni = json.loads(arni_path.read_text(encoding="utf-8")) if arni_path.exists() else None

    bras_list = ", ".join(sorted(t2["scenes"]))
    lines = [
        "# Seiche Acoustic Realism Validation Master Scorecard",
        "",
        f"Generated {datetime.date.today().isoformat()} from Seiche `{t1['seiche']}`.",
        "",
        f"## Tier 1 — Analytical & Perceptual Physics Gates: **{t1['passed_count']} / {t1['total_count']} PASS**",
        "",
        "| ID | Benchmark | Status | Measured |",
        "|---|---|---|---|",
    ]
    for g in t1["gates"]:
        lines.append(f"| {g['gate_id']} | {g['title']} | {'PASS' if g['passed'] else '**FAIL**'} | {g['metric_summary']} |")

    lines += [
        "",
        f"## Tier 2 — BRAS Real-Room Omnidirectional RIRs ({bras_list}; fitted materials)",
        "",
        "| Scene | Config | T20 (JND) | T30 (JND) | EDT (JND) | C80 (JND) | D50 (JND) | Ts (JND) | Spec. RMS 63–16k (dB) | Tail Kurtosis | Tail NED | T30/T20 @1k |",
        "|---|---|---|---|---|---|---|---|---|---|---|---|",
    ]
    for sid, sdict in t2["scenes"].items():
        for rk in ("default, fitted", "hq, fitted"):
            s = sdict[rk]
            lines.append(
                f"| {sid} | {rk.split(',')[0]} | {s['T20']:.1f} | {s['T30']:.1f} | {s['EDT']:.1f} | "
                f"{s['C80']:.1f} | {s['D50']:.1f} | {s['Ts']:.1f} | {s['spectral_rms_63_16k_db']:.2f} | "
                f"{s['tail_kurtosis']:.2f} | {s['tail_ned']:.2f} | {s['t30_over_t20_1k']:.2f} |"
            )

    lines += [
        "",
        f"## Tier 3 — BRAS Real-Room Binaural BRIRs & Perceptual Auralizations ({bras_list})",
        "",
        "| Scene | Config | ITD RMSE (ms) | Early ILD RMSE (dB) | Low-Freq Coh. MAE | IACC_late MAE | Spec. RMS 63–16k (dB) | String Bark RMS (dB) | String MR-STFT (dB) | Noise Bark RMS (dB) |",
        "|---|---|---|---|---|---|---|---|---|---|",
    ]
    for sid, sdict in t3["scenes"].items():
        for cfg in ("default", "hq"):
            s = sdict[cfg]
            lines.append(
                f"| {sid} | {cfg} | {s['itd_rmse_ms']:.3f} | {s['ild_rmse_db']:.2f} | "
                f"{s['coherence_late_lowfreq_mae']:.3f} | {s['iacc_late_mae']:.3f} | {s['spectral_rms_63_16k_db']:.2f} | "
                f"{s['string_bark_rms_db']:.2f} | {s['string_mrstft_db']:.2f} | {s['noise_bark_rms_db']:.2f} |"
            )

    if arni is not None:
        held_out = arni.get("aggregate_held_out") or arni["aggregate"]
        lines += [
            "",
            "## Independent Lab — Aalto Arni Variable Acoustics (4 held-out panel configs, 250 Hz – 4 kHz, 2-endpoint calibrated)",
            "",
            "| Config | T20 (JND) | T30 (JND) | EDT (JND) | C80 (JND) | D50 (JND) | Ts (JND) | Midband T20 r | Midband T20 MAE | Tail Kurtosis | Tail NED |",
            "|---|---|---|---|---|---|---|---|---|---|---|",
        ]
        for rk in ("default, calibrated", "hq, calibrated"):
            a = held_out[rk]
            lines.append(
                f"| {rk.split(',')[0]} | {a['T20']:.1f} | {a['T30']:.1f} | {a['EDT']:.1f} | {a['C80']:.1f} | "
                f"{a['D50']:.1f} | {a['Ts']:.1f} | {a['midband_t20_pearson_r']:.4f} | {a['midband_t20_mae_s']:.3f} s | "
                f"{a['tail_kurtosis']:.2f} | {a['tail_ned']:.2f} |"
            )

    summary = {"seiche": t1["seiche"], "tier1": t1, "tier2": t2, "tier3": t3, "arni": arni}
    (REPORTS_DIR / "VALIDATION_SUMMARY.md").write_text("\n".join(lines) + "\n", encoding="utf-8")
    (REPORTS_DIR / "VALIDATION_SUMMARY.json").write_text(json.dumps(summary, indent=2) + "\n", encoding="utf-8")
    print(f"Master validation scorecard written to {REPORTS_DIR / 'VALIDATION_SUMMARY.md'}")
    return summary


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--rerun", action="store_true", help="re-render BRAS Tier 2 & Tier 3 and Aalto Arni runs")
    parser.add_argument("--skip-arni", action="store_true", help="skip Aalto Arni independent dataset")
    parser.add_argument("--save-baseline", action="store_true", help="snapshot VALIDATION_SUMMARY.json as baseline_snapshot.json")
    args = parser.parse_args()

    t1_gates = tier1_analytical.run_all()
    t2_all = {sid: compare.run_scene(sid, args.rerun) for sid in sorted(SCENES)}
    compare.write_tier2_summary(t2_all)
    t3_all = {sid: binaural.run_scene(sid, args.rerun) for sid in sorted(SCENES)}
    binaural.write_tier3_summary(t3_all)
    if not args.skip_arni and (Path(__file__).resolve().parent / "data" / "arni" / "rirs").exists():
        arni_compare.run_all_configs(list(arni_compare.CONFIGS), args.rerun)

    build_master_summary()
    if args.save_baseline:
        shutil.copy2(REPORTS_DIR / "VALIDATION_SUMMARY.json", REPORTS_DIR / "baseline_snapshot.json")
        shutil.copy2(REPORTS_DIR / "VALIDATION_SUMMARY.md", REPORTS_DIR / "baseline_snapshot.md")
        print(f"Saved baseline snapshot to {REPORTS_DIR / 'baseline_snapshot.md'}")
    if any(not g.passed for g in t1_gates):
        sys.exit(1)


if __name__ == "__main__":
    main()
