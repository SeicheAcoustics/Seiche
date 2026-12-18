# Seiche vs measurement: BRAS CR4 auditorium (Auditorium Maximum, TU Berlin)

Generated 2026-12-18 by `validation/compare.py` from Seiche 03353f5 + uncommitted src changes.
Measured data: BRAS - Benchmark for Room Acoustical Simulation (Aspöck, Brinkmann, Ackermann, Weinzierl, Vorländer, 2020), DOI 10.14279/depositonce-6726.3, CC BY-SA 4.0. Figures and tables are derived from it under the same licence.

## Setup

- Room: CR4 auditorium (Auditorium Maximum, TU Berlin); model volume 8656.63 m³ (documented 8650.0 m³), 5154 triangles, 1475 Seiche surfaces, 20 open edges.
- Measurements: RWTH dodecahedron (omnidirectional) and B&K 4134 microphone, 10 source/microphone pairs, 20.9 °C / 37.5 % RH.
- Materials: BRAS third-octave data reduced to Seiche's octave bands; octave absorption = mean of the three third octaves; scalar scattering = mean of the third octaves 100-5000 Hz.
- SeicheCLI flags for every run: `--method ray --receiver omni --mesh-simplification off --seed 1 --air-absorption on --temperature 20.9 --humidity 37.5`; **default** adds `--max-order 3 --n-rays 10000`; **hq** adds `--max-order 6 --n-rays 200000`.
- Physics parity verified: 100% OBJ `usemtl` → Seiche surface triangle/area match, exact BRAS 6-band surface absorption & per-material scattering, and ISO 9613-1 air absorption at 20.9 °C / 37.5 % RH.
- Analysis: `validation/metrics.py` (pyfar 6th-order octave filters, pyrato EDC; Lundeby compensation for the measured responses). Errors are on the spatial mean over all pairs; JND per ISO 3382-1 (T20/T30/EDT 5 %, C50/C80 1 dB, D50 0.05, Ts 10 ms).

## Gates

**Analysis code vs BRAS published values** (our analysis of the measured responses, third octaves, against the ITA-toolbox spatial means BRAS publishes):

| Parameter | Tolerance | From | Worst band | Error | Pass | Worst below gate band |
|---|---|---|---|---|---|---|
| T20 | 5% | 125 Hz | 125 Hz | -1.16% | yes | 0.53% |
| EDT | 10% | 125 Hz | 125 Hz | -2.67% | yes | 3.39% |
| C80 | 1 | 315 Hz | 1000 Hz | +0.70 | yes | 1.97 |
| D50 | 0.05 | 315 Hz | 500 Hz | +0.05 | yes | 0.09 |

**Direct-sound arrival**, simulated minus measured (gate 1 ms): worst 0.29 ms, pass.

| Pair | Distance (m) | Geometric (ms) | Measured − geometric (ms) | Simulated − measured (ms) |
|---|---|---|---|---|
| LS1 MP1 | 9.62 | 27.99 | -0.19 | +0.09 |
| LS2 MP1 | 12.17 | 35.39 | +0.00 | -0.05 |
| LS1 MP2 | 12.91 | 37.57 | -0.31 | +0.27 |
| LS2 MP2 | 7.08 | 20.60 | -0.12 | +0.02 |
| LS1 MP3 | 14.78 | 42.99 | -0.27 | +0.23 |
| LS2 MP3 | 12.38 | 36.01 | -0.18 | +0.16 |
| LS1 MP4 | 6.21 | 18.08 | +0.06 | -0.09 |
| LS2 MP4 | 13.92 | 40.49 | -0.05 | -0.02 |
| LS1 MP5 | 12.47 | 36.27 | -0.10 | +0.07 |
| LS2 MP5 | 19.52 | 56.80 | -0.34 | +0.29 |

## Summary: mean |error| over the six octave bands, in JND

| Run | Render time | T20 | T30 | EDT | C50 | C80 | D50 | Ts |
|---|---|---|---|---|---|---|---|---|
| default, fitted | cached | 3.2 | 2.7 | 3.0 | 0.9 | 1.0 | 0.8 | 2.3 |
| hq, fitted | cached | 2.6 | 2.3 | 3.0 | 0.9 | 1.1 | 0.8 | 2.5 |
| default, initial | cached | 2.7 | 2.5 | 4.1 | 1.5 | 1.7 | 1.5 | 3.0 |
| hq, initial | cached | 2.7 | 2.5 | 3.8 | 1.6 | 1.6 | 1.6 | 3.1 |

## Per band

Values are spatial means; simulated rows show the error in JND in brackets.

**T20** (s)

| Run | 125 Hz | 250 Hz | 500 Hz | 1000 Hz | 2000 Hz | 4000 Hz |
|---|---|---|---|---|---|---|
| Measured | 2.44 | 2.34 | 2.10 | 2.11 | 1.84 | 1.39 |
| default, fitted | 2.77 (+2.7) | 2.73 (+3.3) | 2.39 (+2.8) | 2.48 (+3.6) | 2.13 (+3.1) | 1.66 (+3.8) |
| hq, fitted | 2.70 (+2.1) | 2.65 (+2.6) | 2.35 (+2.5) | 2.41 (+2.8) | 2.09 (+2.7) | 1.59 (+2.9) |
| default, initial | 3.21 (+6.3) | 2.53 (+1.6) | 2.15 (+0.6) | 2.17 (+0.6) | 1.52 (-3.5) | 1.12 (-3.9) |
| hq, initial | 3.15 (+5.8) | 2.48 (+1.1) | 2.13 (+0.4) | 2.09 (-0.2) | 1.43 (-4.4) | 1.10 (-4.3) |

**T30** (s)

| Run | 125 Hz | 250 Hz | 500 Hz | 1000 Hz | 2000 Hz | 4000 Hz |
|---|---|---|---|---|---|---|
| Measured | 2.42 | 2.37 | 2.07 | 2.09 | 1.84 | 1.43 |
| default, fitted | 2.68 (+2.2) | 2.64 (+2.3) | 2.38 (+2.9) | 2.41 (+3.1) | 2.10 (+2.9) | 1.62 (+2.8) |
| hq, fitted | 2.63 (+1.8) | 2.59 (+1.9) | 2.36 (+2.8) | 2.37 (+2.7) | 2.05 (+2.4) | 1.60 (+2.4) |
| default, initial | 3.03 (+5.1) | 2.51 (+1.2) | 2.16 (+0.9) | 2.11 (+0.2) | 1.49 (-3.8) | 1.13 (-4.1) |
| hq, initial | 2.99 (+4.7) | 2.47 (+0.9) | 2.13 (+0.6) | 2.07 (-0.2) | 1.47 (-4.0) | 1.09 (-4.6) |

**EDT** (s)

| Run | 125 Hz | 250 Hz | 500 Hz | 1000 Hz | 2000 Hz | 4000 Hz |
|---|---|---|---|---|---|---|
| Measured | 2.28 | 2.39 | 2.09 | 2.18 | 1.85 | 1.41 |
| default, fitted | 2.64 (+3.2) | 2.82 (+3.6) | 2.60 (+4.8) | 2.49 (+2.8) | 2.06 (+2.3) | 1.50 (+1.3) |
| hq, fitted | 2.65 (+3.3) | 2.76 (+3.1) | 2.57 (+4.5) | 2.43 (+2.3) | 2.11 (+2.7) | 1.56 (+2.2) |
| default, initial | 3.19 (+8.0) | 2.64 (+2.1) | 2.28 (+1.8) | 2.00 (-1.7) | 1.40 (-4.9) | 0.99 (-6.0) |
| hq, initial | 3.20 (+8.1) | 2.59 (+1.7) | 2.29 (+1.9) | 2.03 (-1.4) | 1.42 (-4.6) | 1.04 (-5.3) |

**C50** (dB)

| Run | 125 Hz | 250 Hz | 500 Hz | 1000 Hz | 2000 Hz | 4000 Hz |
|---|---|---|---|---|---|---|
| Measured | -3.17 | -4.77 | -1.95 | -2.74 | -2.30 | -0.62 |
| default, fitted | -4.99 (-1.8) | -5.71 (-0.9) | -3.67 (-1.7) | -3.06 (-0.3) | -2.54 (-0.2) | -0.80 (-0.2) |
| hq, fitted | -5.20 (-2.0) | -5.72 (-0.9) | -3.74 (-1.8) | -3.11 (-0.4) | -2.41 (-0.1) | -0.66 (-0.0) |
| default, initial | -5.74 (-2.6) | -5.30 (-0.5) | -3.05 (-1.1) | -2.20 (+0.5) | -0.23 (+2.1) | 1.72 (+2.3) |
| hq, initial | -5.97 (-2.8) | -5.31 (-0.5) | -3.13 (-1.2) | -2.26 (+0.5) | -0.13 (+2.2) | 1.84 (+2.5) |

**C80** (dB)

| Run | 125 Hz | 250 Hz | 500 Hz | 1000 Hz | 2000 Hz | 4000 Hz |
|---|---|---|---|---|---|---|
| Measured | -0.55 | -2.04 | 0.20 | -0.49 | 0.05 | 2.05 |
| default, fitted | -2.35 (-1.8) | -3.60 (-1.6) | -1.57 (-1.8) | -0.86 (-0.4) | -0.30 (-0.4) | 1.68 (-0.4) |
| hq, fitted | -2.37 (-1.8) | -3.46 (-1.4) | -1.68 (-1.9) | -1.07 (-0.6) | -0.35 (-0.4) | 1.54 (-0.5) |
| default, initial | -3.15 (-2.6) | -3.18 (-1.1) | -0.91 (-1.1) | 0.10 (+0.6) | 2.24 (+2.2) | 4.53 (+2.5) |
| hq, initial | -3.21 (-2.7) | -3.03 (-1.0) | -1.02 (-1.2) | -0.13 (+0.4) | 2.18 (+2.1) | 4.35 (+2.3) |

**D50**

| Run | 125 Hz | 250 Hz | 500 Hz | 1000 Hz | 2000 Hz | 4000 Hz |
|---|---|---|---|---|---|---|
| Measured | 0.33 | 0.27 | 0.39 | 0.35 | 0.37 | 0.47 |
| default, fitted | 0.26 (-1.4) | 0.23 (-0.9) | 0.31 (-1.7) | 0.34 (-0.3) | 0.36 (-0.2) | 0.46 (-0.2) |
| hq, fitted | 0.25 (-1.7) | 0.23 (-0.8) | 0.30 (-1.8) | 0.33 (-0.4) | 0.37 (-0.1) | 0.46 (-0.1) |
| default, initial | 0.23 (-2.0) | 0.24 (-0.6) | 0.34 (-1.1) | 0.38 (+0.6) | 0.49 (+2.3) | 0.59 (+2.6) |
| hq, initial | 0.22 (-2.3) | 0.24 (-0.5) | 0.33 (-1.2) | 0.38 (+0.5) | 0.49 (+2.4) | 0.60 (+2.7) |

**Ts** (s)

| Run | 125 Hz | 250 Hz | 500 Hz | 1000 Hz | 2000 Hz | 4000 Hz |
|---|---|---|---|---|---|---|
| Measured | 0.15 | 0.17 | 0.13 | 0.14 | 0.12 | 0.090 |
| default, fitted | 0.18 (+2.7) | 0.20 (+3.8) | 0.17 (+3.9) | 0.16 (+1.5) | 0.13 (+1.0) | 0.097 (+0.6) |
| hq, fitted | 0.18 (+3.3) | 0.20 (+3.9) | 0.17 (+4.2) | 0.16 (+1.7) | 0.14 (+1.3) | 0.099 (+0.8) |
| default, initial | 0.21 (+6.1) | 0.19 (+2.4) | 0.15 (+2.0) | 0.13 (-1.1) | 0.087 (-3.7) | 0.061 (-2.9) |
| hq, initial | 0.22 (+6.7) | 0.19 (+2.4) | 0.15 (+2.3) | 0.13 (-0.9) | 0.088 (-3.6) | 0.063 (-2.8) |

## Relative level between positions

Each pair's broadband level relative to the mean over pairs (SeicheCLI applies one gain to all pairs of a run, so relative levels survive). RMS difference, simulated vs measured:

- default, fitted: 0.97 dB (worst 2.58 dB)
- hq, fitted: 0.76 dB (worst 1.63 dB)
- default, initial: 0.91 dB (worst 2.40 dB)
- hq, initial: 0.68 dB (worst 1.40 dB)

## Simulated response length

Mean simulated impulse-response length against the measured T30 (spatial mean, 1 kHz): 2.09 s.

- default, fitted: 3.81 s
- hq, fitted: 4.17 s
- default, initial: 4.46 s
- hq, initial: 4.89 s

## Spectral balance (63 Hz – 16 kHz relative to 1 kHz, dB)

| Run | 63 Hz | 125 Hz | 250 Hz | 500 Hz | 1000 Hz | 2000 Hz | 4000 Hz | 8000 Hz | 16000 Hz | RMS err (63–16k) |
|---|---|---|---|---|---|---|---|---|---|---|
| Measured | -12.2 | -9.9 | -5.9 | -2.5 | +0.0 | -3.1 | +3.4 | +4.3 | +2.8 | – |
| default, fitted | -11.2 | -7.9 | -5.7 | -3.3 | +0.0 | +2.2 | +3.8 | +3.4 | -0.4 | 2.24 dB |
| hq, fitted | -11.0 | -8.1 | -5.8 | -3.5 | +0.0 | +2.1 | +3.7 | +3.2 | -0.5 | 2.23 dB |
| default, initial | -9.8 | -6.5 | -5.4 | -3.1 | +0.0 | +1.0 | +2.6 | +2.9 | -0.4 | 2.32 dB |
| hq, initial | -9.6 | -6.6 | -5.5 | -3.2 | +0.0 | +0.9 | +2.5 | +2.7 | -0.5 | 2.33 dB |

## Perceptual tail quality & decay completeness

| Run | Median tail kurtosis (Gaussian=3.0) | Median NED (Gaussian=1.0) | T30 / T20 @ 1 kHz |
|---|---|---|---|
| Measured | 3.05 | 1.00 | 0.99 |
| default, fitted | 3.72 | 0.97 | 0.97 |
| hq, fitted | 3.41 | 0.95 | 0.98 |
| default, initial | 3.80 | 0.98 | 0.97 |
| hq, initial | 3.45 | 0.98 | 0.99 |

## Order & ray-count convergence (`hq` minus `default`, mean |diff| in JND)

- fitted: T20 0.53 JND, EDT 0.40 JND, C80 0.11 JND, D50 0.13 JND, Ts 0.25 JND
- initial: T20 0.54 JND, EDT 0.36 JND, C80 0.13 JND, D50 0.12 JND, Ts 0.25 JND

## Figures

![Parameters per octave band](CR4-parameters.png)

![Energy decay curves](CR4-decays.png)
