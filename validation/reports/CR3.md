# Seiche vs measurement: BRAS CR3 chamber music hall (Konzerthaus Berlin)

Generated 2026-12-18 by `validation/compare.py` from Seiche 03353f5 + uncommitted src changes.
Measured data: BRAS - Benchmark for Room Acoustical Simulation (Aspöck, Brinkmann, Ackermann, Weinzierl, Vorländer, 2020), DOI 10.14279/depositonce-6726.3, CC BY-SA 4.0. Figures and tables are derived from it under the same licence.

## Setup

- Room: CR3 chamber music hall (Konzerthaus Berlin); model volume 3330.62 m³ (documented 2350.0 m³), 2593 triangles, 939 Seiche surfaces, 11 open edges. The published model includes the attic under the pitched roof: 951 m³ lies above the 7.62 m flat ceiling, leaving 2378 m³ below it (BRAS documents 2350 m³ excluding the attic). The flat ceiling closes the attic off above the audience, but over the stage and the rear the attic is open to the hall. Everything is on one SketchUp tag, so the model is used as published.
- Measurements: RWTH dodecahedron (omnidirectional) and B&K 4134 microphone, 10 source/microphone pairs, 22.4 °C / 40.9 % RH.
- Materials: BRAS third-octave data reduced to Seiche's octave bands; octave absorption = mean of the three third octaves; scalar scattering = mean of the third octaves 100-5000 Hz.
- SeicheCLI flags for every run: `--method ray --receiver omni --mesh-simplification off --seed 1 --air-absorption on --temperature 22.4 --humidity 40.9`; **default** adds `--max-order 3 --n-rays 10000`; **hq** adds `--max-order 6 --n-rays 200000`.
- Physics parity verified: 100% OBJ `usemtl` → Seiche surface triangle/area match, exact BRAS 6-band surface absorption & per-material scattering, and ISO 9613-1 air absorption at 22.4 °C / 40.9 % RH.
- Analysis: `validation/metrics.py` (pyfar 6th-order octave filters, pyrato EDC; Lundeby compensation for the measured responses). Errors are on the spatial mean over all pairs; JND per ISO 3382-1 (T20/T30/EDT 5 %, C50/C80 1 dB, D50 0.05, Ts 10 ms).

## Gates

**Analysis code vs BRAS published values** (our analysis of the measured responses, third octaves, against the ITA-toolbox spatial means BRAS publishes):

| Parameter | Tolerance | From | Worst band | Error | Pass | Worst below gate band |
|---|---|---|---|---|---|---|
| T20 | 5% | 125 Hz | 125 Hz | -1.08% | yes | 0.23% |
| EDT | 10% | 125 Hz | 315 Hz | -2.20% | yes | 7.39% |
| C80 | 1 | 315 Hz | 315 Hz | -0.54 | yes | 2.09 |
| D50 | 0.05 | 315 Hz | 1600 Hz | -0.04 | yes | 0.11 |

**Direct-sound arrival**, simulated minus measured (gate 1 ms): worst 0.57 ms, pass.

| Pair | Distance (m) | Geometric (ms) | Measured − geometric (ms) | Simulated − measured (ms) |
|---|---|---|---|---|
| LS1 MP1 | 10.13 | 29.38 | +0.00 | -0.05 |
| LS2 MP1 | 11.40 | 33.07 | -0.01 | -0.02 |
| LS1 MP2 | 4.57 | 13.27 | +0.06 | -0.11 |
| LS2 MP2 | 7.81 | 22.67 | -0.22 | +0.11 |
| LS1 MP3 | 11.31 | 32.82 | -0.13 | +0.02 |
| LS2 MP3 | 13.33 | 38.69 | -0.21 | +0.14 |
| LS1 MP4 | 9.08 | 26.34 | -0.61 | +0.57 |
| LS2 MP4 | 9.26 | 26.87 | -0.54 | +0.50 |
| LS1 MP5 | 15.69 | 45.53 | +0.02 | -0.07 |
| LS2 MP5 | 16.13 | 46.82 | -0.06 | +0.02 |

## Summary: mean |error| over the six octave bands, in JND

| Run | Render time | T20 | T30 | EDT | C50 | C80 | D50 | Ts |
|---|---|---|---|---|---|---|---|---|
| default, fitted | cached | 4.3 | 4.3 | 2.6 | 1.1 | 1.2 | 1.1 | 1.6 |
| hq, fitted | cached | 4.2 | 3.9 | 3.2 | 0.9 | 1.1 | 0.9 | 1.7 |
| default, initial | cached | 6.6 | 6.0 | 4.9 | 1.7 | 1.8 | 1.7 | 3.0 |
| hq, initial | cached | 6.1 | 5.7 | 5.4 | 1.7 | 1.7 | 1.7 | 3.1 |

## Per band

Values are spatial means; simulated rows show the error in JND in brackets.

**T20** (s)

| Run | 125 Hz | 250 Hz | 500 Hz | 1000 Hz | 2000 Hz | 4000 Hz |
|---|---|---|---|---|---|---|
| Measured | 1.58 | 1.47 | 1.28 | 1.34 | 1.31 | 1.03 |
| default, fitted | 2.07 (+6.2) | 1.69 (+2.9) | 1.62 (+5.3) | 1.64 (+4.6) | 1.59 (+4.3) | 1.17 (+2.8) |
| hq, fitted | 2.01 (+5.5) | 1.67 (+2.6) | 1.60 (+5.1) | 1.63 (+4.4) | 1.57 (+4.1) | 1.22 (+3.7) |
| default, initial | 2.45 (+11.1) | 2.51 (+14.0) | 1.87 (+9.3) | 1.53 (+2.8) | 1.21 (-1.6) | 0.98 (-0.9) |
| hq, initial | 2.41 (+10.5) | 2.45 (+13.3) | 1.82 (+8.6) | 1.54 (+3.0) | 1.27 (-0.6) | 1.06 (+0.7) |

**T30** (s)

| Run | 125 Hz | 250 Hz | 500 Hz | 1000 Hz | 2000 Hz | 4000 Hz |
|---|---|---|---|---|---|---|
| Measured | 1.65 | 1.45 | 1.29 | 1.33 | 1.32 | 1.06 |
| default, fitted | 1.91 (+3.2) | 1.70 (+3.5) | 1.61 (+4.9) | 1.68 (+5.2) | 1.66 (+5.2) | 1.25 (+3.7) |
| hq, fitted | 1.90 (+3.0) | 1.68 (+3.2) | 1.59 (+4.7) | 1.64 (+4.6) | 1.60 (+4.3) | 1.24 (+3.5) |
| default, initial | 2.37 (+8.7) | 2.47 (+14.2) | 1.85 (+8.6) | 1.58 (+3.7) | 1.35 (+0.5) | 1.08 (+0.5) |
| hq, initial | 2.34 (+8.4) | 2.39 (+13.1) | 1.83 (+8.4) | 1.56 (+3.3) | 1.35 (+0.4) | 1.10 (+0.8) |

**EDT** (s)

| Run | 125 Hz | 250 Hz | 500 Hz | 1000 Hz | 2000 Hz | 4000 Hz |
|---|---|---|---|---|---|---|
| Measured | 1.57 | 1.34 | 1.33 | 1.31 | 1.23 | 1.04 |
| default, fitted | 1.59 (+0.2) | 1.63 (+4.5) | 1.48 (+2.3) | 1.49 (+2.8) | 1.48 (+3.9) | 1.14 (+2.0) |
| hq, fitted | 1.65 (+0.9) | 1.70 (+5.5) | 1.51 (+2.7) | 1.53 (+3.4) | 1.51 (+4.5) | 1.16 (+2.4) |
| default, initial | 2.03 (+5.9) | 2.32 (+14.8) | 1.70 (+5.6) | 1.38 (+1.1) | 1.14 (-1.5) | 1.01 (-0.6) |
| hq, initial | 2.14 (+7.2) | 2.40 (+15.9) | 1.74 (+6.2) | 1.42 (+1.6) | 1.18 (-0.9) | 1.02 (-0.3) |

**C50** (dB)

| Run | 125 Hz | 250 Hz | 500 Hz | 1000 Hz | 2000 Hz | 4000 Hz |
|---|---|---|---|---|---|---|
| Measured | -2.74 | -1.61 | -1.38 | -1.19 | -1.40 | 0.47 |
| default, fitted | -4.35 (-1.6) | -3.87 (-2.3) | -1.96 (-0.6) | -2.14 (-1.0) | -1.74 (-0.3) | -0.38 (-0.9) |
| hq, fitted | -4.38 (-1.6) | -3.67 (-2.1) | -1.72 (-0.3) | -1.83 (-0.6) | -1.46 (-0.1) | -0.09 (-0.6) |
| default, initial | -5.49 (-2.7) | -6.21 (-4.6) | -2.77 (-1.4) | -1.58 (-0.4) | -0.11 (+1.3) | 0.51 (+0.0) |
| hq, initial | -5.45 (-2.7) | -5.91 (-4.3) | -2.53 (-1.2) | -1.35 (-0.2) | 0.21 (+1.6) | 0.84 (+0.4) |

**C80** (dB)

| Run | 125 Hz | 250 Hz | 500 Hz | 1000 Hz | 2000 Hz | 4000 Hz |
|---|---|---|---|---|---|---|
| Measured | 0.54 | 0.74 | 1.36 | 1.74 | 1.67 | 3.35 |
| default, fitted | -1.89 (-2.4) | -0.54 (-1.3) | 0.75 (-0.6) | 0.38 (-1.4) | 0.75 (-0.9) | 2.51 (-0.8) |
| hq, fitted | -1.72 (-2.3) | -0.58 (-1.3) | 0.93 (-0.4) | 0.59 (-1.1) | 0.93 (-0.7) | 2.64 (-0.7) |
| default, initial | -3.00 (-3.5) | -3.11 (-3.8) | -0.10 (-1.5) | 0.99 (-0.7) | 2.62 (+0.9) | 3.57 (+0.2) |
| hq, initial | -2.83 (-3.4) | -2.99 (-3.7) | 0.03 (-1.3) | 1.16 (-0.6) | 2.79 (+1.1) | 3.71 (+0.4) |

**D50**

| Run | 125 Hz | 250 Hz | 500 Hz | 1000 Hz | 2000 Hz | 4000 Hz |
|---|---|---|---|---|---|---|
| Measured | 0.36 | 0.41 | 0.42 | 0.43 | 0.42 | 0.53 |
| default, fitted | 0.28 (-1.6) | 0.30 (-2.2) | 0.39 (-0.7) | 0.38 (-1.0) | 0.40 (-0.4) | 0.48 (-1.0) |
| hq, fitted | 0.28 (-1.6) | 0.31 (-2.1) | 0.40 (-0.4) | 0.40 (-0.7) | 0.42 (-0.1) | 0.50 (-0.6) |
| default, initial | 0.23 (-2.5) | 0.20 (-4.2) | 0.35 (-1.5) | 0.41 (-0.4) | 0.49 (+1.5) | 0.53 (+0.0) |
| hq, initial | 0.23 (-2.5) | 0.22 (-4.0) | 0.36 (-1.2) | 0.42 (-0.2) | 0.51 (+1.8) | 0.55 (+0.4) |

**Ts** (s)

| Run | 125 Hz | 250 Hz | 500 Hz | 1000 Hz | 2000 Hz | 4000 Hz |
|---|---|---|---|---|---|---|
| Measured | 0.11 | 0.099 | 0.095 | 0.092 | 0.090 | 0.069 |
| default, fitted | 0.13 (+2.2) | 0.12 (+2.4) | 0.10 (+1.0) | 0.11 (+1.6) | 0.10 (+1.2) | 0.078 (+0.9) |
| hq, fitted | 0.14 (+2.4) | 0.13 (+2.7) | 0.10 (+1.0) | 0.11 (+1.7) | 0.10 (+1.3) | 0.078 (+0.9) |
| default, initial | 0.16 (+5.1) | 0.18 (+8.3) | 0.12 (+2.6) | 0.099 (+0.7) | 0.077 (-1.3) | 0.067 (-0.2) |
| hq, initial | 0.17 (+5.3) | 0.18 (+8.5) | 0.12 (+2.7) | 0.100 (+0.8) | 0.078 (-1.2) | 0.067 (-0.2) |

## Relative level between positions

Each pair's broadband level relative to the mean over pairs (SeicheCLI applies one gain to all pairs of a run, so relative levels survive). RMS difference, simulated vs measured:

- default, fitted: 0.62 dB (worst 0.87 dB)
- hq, fitted: 0.63 dB (worst 1.04 dB)
- default, initial: 0.59 dB (worst 0.88 dB)
- hq, initial: 0.59 dB (worst 1.04 dB)

## Simulated response length

Mean simulated impulse-response length against the measured T30 (spatial mean, 1 kHz): 1.33 s.

- default, fitted: 2.88 s
- hq, fitted: 3.27 s
- default, initial: 3.54 s
- hq, initial: 4.02 s

## Spectral balance (63 Hz – 16 kHz relative to 1 kHz, dB)

| Run | 63 Hz | 125 Hz | 250 Hz | 500 Hz | 1000 Hz | 2000 Hz | 4000 Hz | 8000 Hz | 16000 Hz | RMS err (63–16k) |
|---|---|---|---|---|---|---|---|---|---|---|
| Measured | -12.5 | -10.5 | -6.1 | -3.3 | +0.0 | -2.5 | +4.7 | +6.1 | +5.4 | – |
| default, fitted | -10.4 | -7.6 | -6.4 | -3.3 | +0.0 | +2.6 | +4.3 | +4.7 | +1.3 | 2.52 dB |
| hq, fitted | -10.4 | -7.7 | -6.5 | -3.3 | +0.0 | +2.6 | +4.2 | +4.7 | +1.3 | 2.51 dB |
| default, initial | -9.0 | -6.2 | -3.8 | -2.2 | +0.0 | +1.6 | +4.0 | +4.6 | +1.5 | 2.82 dB |
| hq, initial | -9.0 | -6.2 | -3.9 | -2.1 | +0.0 | +1.6 | +3.9 | +4.6 | +1.5 | 2.81 dB |

## Perceptual tail quality & decay completeness

| Run | Median tail kurtosis (Gaussian=3.0) | Median NED (Gaussian=1.0) | T30 / T20 @ 1 kHz |
|---|---|---|---|
| Measured | 3.21 | 1.00 | 1.00 |
| default, fitted | 3.79 | 0.96 | 1.02 |
| hq, fitted | 3.53 | 0.96 | 1.01 |
| default, initial | 3.52 | 1.00 | 1.03 |
| hq, initial | 3.31 | 0.99 | 1.01 |

## Order & ray-count convergence (`hq` minus `default`, mean |diff| in JND)

- fitted: T20 0.34 JND, EDT 0.55 JND, C80 0.15 JND, D50 0.23 JND, Ts 0.11 JND
- initial: T20 0.68 JND, EDT 0.60 JND, C80 0.15 JND, D50 0.25 JND, Ts 0.10 JND

## Figures

![Parameters per octave band](CR3-parameters.png)

![Energy decay curves](CR3-decays.png)
