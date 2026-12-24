# Seiche vs Measurement: Aalto University Variable Acoustics Room (Arni)

Generated 2026-12-24 by `validation/arni_compare.py` from Seiche `5e26041`.
Measured data: Aalto Arni Variable Acoustics Dataset (Prawda, Schlecht, Välimäki, 2022), DOI 10.5281/zenodo.6985104, CC BY 4.0.

## Setup

- Room: 8.90 m × 6.30 m × 3.60 m (201.85 m³), watertight model with 55 variable acoustic panels (0.60 m × 2.40 m = 1.44 m² each; 35 wall + 20 ceiling), 1 omnidirectional source (`S1`) and 5 omni microphones (`M1`–`M5`) placed per `Arni_layout.jpg`.
- Materials: Evaluated with both **calibrated** absorption (fitted via Eyring strictly to the two extreme endpoints `C55_all_closed` and `C00_all_open`, following Prawda et al. JASA 2022, leaving the 4 intermediate and asymmetric wall-vs-ceiling configurations 100% out-of-sample) and **initial** (uncalibrated Table II).
- SeicheCLI flags: `--method ray --receiver omni --mesh-simplification off --seed 1 --air-absorption on --temperature 21.0 --humidity 40.0`; **default** adds `--max-order 3 --n-rays 10000`; **hq** adds `--max-order 6 --n-rays 100000`.
- Primary JND summary is averaged over the 5 tabulated bands (250 Hz – 4 kHz), matching Prawda et al. (2022) (125 Hz lies below Arni's ~180 Hz Schroeder frequency and is not tabulated in Table II).

## Configuration Sweep Summary (250 Hz – 4 kHz mean |error| in JND, `hq, calibrated`)

| Config | Role | Closed/55 | Meas T20 @1k | Sim T20 @1k | T20 (JND) | T30 (JND) | EDT (JND) | C80 (JND) | D50 (JND) | Ts (JND) | Kurtosis | NED |
|---|---|---|---|---|---|---|---|---|---|---|---|---|
| C00_all_open | cal. endpoint | 0 | 0.30 s | 0.35 s | 2.6 | 5.4 | 3.4 | 2.3 | 0.5 | 0.3 | – | – |
| C20_walls_open | held-out | 20 | 0.60 s | 0.45 s | 4.5 | 5.2 | 3.7 | 1.6 | 0.8 | 0.4 | – | – |
| C27_half | held-out | 27 | 0.54 s | 0.58 s | 4.5 | 3.0 | 2.4 | 1.1 | 0.4 | 0.2 | 3.83 | 0.98 |
| C35_ceil_open | held-out | 35 | 0.87 s | 0.78 s | 2.2 | 3.4 | 1.8 | 0.3 | 0.6 | 0.4 | 3.71 | 0.98 |
| C47_mostly_closed | held-out | 47 | 1.11 s | 0.93 s | 2.4 | 4.0 | 1.4 | 0.5 | 0.7 | 0.5 | 3.47 | 0.99 |
| C55_all_closed | cal. endpoint | 55 | 1.21 s | 1.26 s | 0.5 | 0.6 | 2.0 | 0.5 | 0.3 | 0.6 | 3.28 | 1.01 |

## Out-of-Sample Held-Out Scorecard (`C20_walls_open`, `C27_half`, `C35_ceil_open`, `C47_mostly_closed`)

| Run | T20 (JND) | T30 (JND) | EDT (JND) | C80 (JND) | D50 (JND) | Ts (JND) | Midband T20 r | Midband T20 MAE | Kurtosis | NED |
|---|---|---|---|---|---|---|---|---|---|---|
| default, calibrated | 3.1 | 4.0 | 2.5 | 1.0 | 0.7 | 0.4 | 0.9451 | 0.113 s | 4.01 | 0.96 |
| hq, calibrated | 3.4 | 3.9 | 2.3 | 0.9 | 0.6 | 0.4 | 0.9247 | 0.120 s | 3.67 | 0.98 |
| default, initial | 14.4 | 11.4 | 17.0 | 4.6 | 3.6 | 3.9 | 0.9410 | 0.530 s | 3.56 | 0.97 |
| hq, initial | 13.8 | 10.9 | 16.5 | 4.4 | 3.7 | 3.8 | 0.9411 | 0.514 s | 3.27 | 0.99 |

## All-6-Configuration Aggregate

| Run | T20 (JND) | T30 (JND) | EDT (JND) | C80 (JND) | D50 (JND) | Ts (JND) | Midband T20 r | Midband T20 MAE | Kurtosis | NED |
|---|---|---|---|---|---|---|---|---|---|---|
| default, calibrated | 2.5 | 3.3 | 2.3 | 1.1 | 0.6 | 0.4 | 0.9584 | 0.086 s | 3.85 | 0.97 |
| hq, calibrated | 2.8 | 3.6 | 2.5 | 1.1 | 0.5 | 0.4 | 0.9517 | 0.092 s | 3.57 | 0.99 |
| default, initial | 17.5 | 15.1 | 20.0 | 5.3 | 3.7 | 5.3 | 0.8836 | 0.764 s | 3.52 | 0.97 |
| hq, initial | 17.2 | 15.1 | 19.8 | 5.1 | 3.8 | 5.3 | 0.8831 | 0.753 s | 3.30 | 0.99 |

## Per-Band T20 (s) — Measured vs Seiche `hq, calibrated`

| Config | Source | 125 Hz | 250 Hz | 500 Hz | 1000 Hz | 2000 Hz | 4000 Hz |
|---|---|---|---|---|---|---|---|
| C00_all_open | Measured | 0.27 | 0.22 | 0.30 | 0.30 | 0.48 | 0.46 |
| C00_all_open | Seiche hq (cal.) | 0.31 | 0.29 | 0.33 | 0.35 | 0.49 | 0.48 |
| C20_walls_open | Measured | 0.67 | 0.79 | 0.73 | 0.60 | 0.59 | 0.56 |
| C20_walls_open | Seiche hq (cal.) | 0.39 | 0.47 | 0.44 | 0.45 | 0.61 | 0.58 |
| C27_half | Measured | 0.39 | 0.40 | 0.45 | 0.53 | 0.70 | 0.62 |
| C27_half | Seiche hq (cal.) | 0.47 | 0.64 | 0.58 | 0.58 | 0.72 | 0.66 |
| C35_ceil_open | Measured | 0.66 | 0.75 | 1.05 | 0.87 | 0.89 | 0.73 |
| C35_ceil_open | Seiche hq (cal.) | 0.67 | 0.90 | 0.84 | 0.78 | 0.87 | 0.76 |
| C47_mostly_closed | Measured | 0.85 | 1.14 | 1.33 | 1.11 | 0.95 | 0.81 |
| C47_mostly_closed | Seiche hq (cal.) | 0.80 | 1.03 | 0.98 | 0.93 | 0.99 | 0.84 |
| C55_all_closed | Measured | 1.02 | 1.45 | 1.28 | 1.21 | 1.13 | 0.93 |
| C55_all_closed | Seiche hq (cal.) | 1.14 | 1.45 | 1.33 | 1.26 | 1.17 | 0.96 |

## Figures

![Arni sweep](arni-sweep.png)
