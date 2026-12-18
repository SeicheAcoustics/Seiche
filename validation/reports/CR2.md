# Seiche vs measurement: BRAS CR2 seminar room (RWTH Aachen)

Generated 2026-12-18 by `validation/compare.py` from Seiche 03353f5 + uncommitted src changes.
Measured data: BRAS - Benchmark for Room Acoustical Simulation (Aspöck, Brinkmann, Ackermann, Weinzierl, Vorländer, 2020), DOI 10.14279/depositonce-6726.3, CC BY-SA 4.0. Figures and tables are derived from it under the same licence.

## Setup

- Room: CR2 seminar room (RWTH Aachen); model volume 146.09 m³ (documented 145.0 m³), 505 triangles, 113 Seiche surfaces, 7 open edges.
- Measurements: RWTH dodecahedron (omnidirectional) and B&K 4134 microphone, 10 source/microphone pairs, 19.5 °C / 41.7 % RH.
- Materials: BRAS third-octave data reduced to Seiche's octave bands; octave absorption = mean of the three third octaves; scalar scattering = mean of the third octaves 100-5000 Hz.
- SeicheCLI flags for every run: `--method ray --receiver omni --mesh-simplification off --seed 1 --air-absorption on --temperature 19.5 --humidity 41.7`; **default** adds `--max-order 3 --n-rays 10000`; **hq** adds `--max-order 6 --n-rays 200000`.
- Physics parity verified: 100% OBJ `usemtl` → Seiche surface triangle/area match, exact BRAS 6-band surface absorption & per-material scattering, and ISO 9613-1 air absorption at 19.5 °C / 41.7 % RH.
- Analysis: `validation/metrics.py` (pyfar 6th-order octave filters, pyrato EDC; Lundeby compensation for the measured responses). Errors are on the spatial mean over all pairs; JND per ISO 3382-1 (T20/T30/EDT 5 %, C50/C80 1 dB, D50 0.05, Ts 10 ms).

## Gates

**Analysis code vs BRAS published values** (our analysis of the measured responses, third octaves, against the ITA-toolbox spatial means BRAS publishes):

| Parameter | Tolerance | From | Worst band | Error | Pass | Worst below gate band |
|---|---|---|---|---|---|---|
| T20 | 5% | 125 Hz | 125 Hz | -1.18% | yes | 1.13% |
| EDT | 10% | 125 Hz | 125 Hz | +2.22% | yes | 8.46% |
| C80 | 1 | 315 Hz | 400 Hz | -0.41 | yes | 3.35 |
| D50 | 0.05 | 315 Hz | 400 Hz | -0.03 | yes | 0.12 |

**Direct-sound arrival**, simulated minus measured (gate 1 ms): worst 0.77 ms, pass.

| Pair | Distance (m) | Geometric (ms) | Measured − geometric (ms) | Simulated − measured (ms) |
|---|---|---|---|---|
| LS1 MP1 | 4.44 | 12.96 | +0.08 | -0.18 |
| LS2 MP1 | 1.90 | 5.54 | +0.13 | -0.20 |
| LS1 MP2 | 2.50 | 7.30 | -0.56 | +0.50 |
| LS2 MP2 | 3.09 | 9.00 | +0.73 | -0.77 |
| LS1 MP3 | 2.05 | 5.99 | -0.44 | +0.39 |
| LS2 MP3 | 3.73 | 10.88 | -0.36 | +0.34 |
| LS1 MP4 | 3.11 | 9.07 | +0.05 | -0.09 |
| LS2 MP4 | 3.41 | 9.93 | +0.09 | -0.11 |
| LS1 MP5 | 2.30 | 6.70 | -0.03 | -0.05 |
| LS2 MP5 | 4.46 | 13.01 | +0.05 | -0.11 |

## Summary: mean |error| over the six octave bands, in JND

| Run | Render time | T20 | T30 | EDT | C50 | C80 | D50 | Ts |
|---|---|---|---|---|---|---|---|---|
| default, fitted | cached | 1.3 | 1.1 | 1.4 | 0.9 | 0.9 | 1.0 | 1.3 |
| hq, fitted | cached | 1.3 | 1.2 | 1.6 | 0.9 | 1.0 | 0.9 | 1.4 |
| default, initial | cached | 4.9 | 4.7 | 5.2 | 1.7 | 1.8 | 1.7 | 3.2 |
| hq, initial | cached | 4.9 | 4.7 | 5.2 | 1.6 | 1.9 | 1.6 | 3.2 |

## Per band

Values are spatial means; simulated rows show the error in JND in brackets.

**T20** (s)

| Run | 125 Hz | 250 Hz | 500 Hz | 1000 Hz | 2000 Hz | 4000 Hz |
|---|---|---|---|---|---|---|
| Measured | 1.32 | 1.71 | 2.00 | 1.94 | 1.74 | 1.54 |
| default, fitted | 1.49 (+2.5) | 1.64 (-0.9) | 2.11 (+1.1) | 2.03 (+1.0) | 1.82 (+1.0) | 1.63 (+1.2) |
| hq, fitted | 1.51 (+2.7) | 1.66 (-0.7) | 2.12 (+1.2) | 2.03 (+1.0) | 1.83 (+1.1) | 1.64 (+1.2) |
| default, initial | 2.54 (+18.3) | 1.67 (-0.5) | 1.72 (-2.8) | 1.76 (-1.8) | 1.59 (-1.7) | 1.22 (-4.2) |
| hq, initial | 2.56 (+18.7) | 1.69 (-0.3) | 1.72 (-2.8) | 1.76 (-1.8) | 1.59 (-1.7) | 1.23 (-4.1) |

**T30** (s)

| Run | 125 Hz | 250 Hz | 500 Hz | 1000 Hz | 2000 Hz | 4000 Hz |
|---|---|---|---|---|---|---|
| Measured | 1.36 | 1.79 | 2.02 | 1.94 | 1.75 | 1.55 |
| default, fitted | 1.49 (+2.0) | 1.68 (-1.2) | 2.10 (+0.8) | 2.03 (+0.9) | 1.83 (+0.9) | 1.64 (+1.1) |
| hq, fitted | 1.50 (+2.2) | 1.69 (-1.1) | 2.10 (+0.8) | 2.03 (+0.9) | 1.83 (+0.9) | 1.64 (+1.1) |
| default, initial | 2.49 (+16.7) | 1.71 (-0.9) | 1.69 (-3.2) | 1.77 (-1.8) | 1.60 (-1.7) | 1.23 (-4.2) |
| hq, initial | 2.50 (+16.8) | 1.73 (-0.7) | 1.70 (-3.2) | 1.77 (-1.7) | 1.60 (-1.7) | 1.23 (-4.2) |

**EDT** (s)

| Run | 125 Hz | 250 Hz | 500 Hz | 1000 Hz | 2000 Hz | 4000 Hz |
|---|---|---|---|---|---|---|
| Measured | 1.34 | 1.48 | 1.97 | 1.91 | 1.72 | 1.57 |
| default, fitted | 1.37 (+0.4) | 1.75 (+3.7) | 2.13 (+1.7) | 2.00 (+1.0) | 1.83 (+1.2) | 1.60 (+0.4) |
| hq, fitted | 1.42 (+1.1) | 1.75 (+3.7) | 2.14 (+1.8) | 2.03 (+1.3) | 1.84 (+1.4) | 1.61 (+0.5) |
| default, initial | 2.44 (+16.3) | 1.75 (+3.6) | 1.69 (-2.9) | 1.73 (-1.9) | 1.59 (-1.5) | 1.17 (-5.0) |
| hq, initial | 2.46 (+16.7) | 1.75 (+3.6) | 1.68 (-2.9) | 1.76 (-1.6) | 1.60 (-1.5) | 1.18 (-5.0) |

**C50** (dB)

| Run | 125 Hz | 250 Hz | 500 Hz | 1000 Hz | 2000 Hz | 4000 Hz |
|---|---|---|---|---|---|---|
| Measured | -2.53 | -1.82 | -3.75 | -3.45 | -2.42 | -2.50 |
| default, fitted | -3.72 (-1.2) | -4.26 (-2.4) | -3.92 (-0.2) | -4.02 (-0.6) | -3.45 (-1.0) | -2.26 (+0.2) |
| hq, fitted | -3.87 (-1.3) | -3.78 (-2.0) | -3.79 (-0.0) | -4.07 (-0.6) | -3.36 (-0.9) | -2.30 (+0.2) |
| default, initial | -6.52 (-4.0) | -4.25 (-2.4) | -2.66 (+1.1) | -3.26 (+0.2) | -2.67 (-0.2) | -0.48 (+2.0) |
| hq, initial | -6.87 (-4.3) | -3.78 (-2.0) | -2.54 (+1.2) | -3.30 (+0.2) | -2.56 (-0.1) | -0.50 (+2.0) |

**C80** (dB)

| Run | 125 Hz | 250 Hz | 500 Hz | 1000 Hz | 2000 Hz | 4000 Hz |
|---|---|---|---|---|---|---|
| Measured | 1.04 | 0.84 | -1.30 | -0.86 | -0.02 | 0.13 |
| default, fitted | -1.26 (-2.3) | -1.04 (-1.9) | -1.47 (-0.2) | -1.27 (-0.4) | -0.80 (-0.8) | 0.19 (+0.1) |
| hq, fitted | -1.95 (-3.0) | -0.80 (-1.6) | -1.41 (-0.1) | -1.39 (-0.5) | -0.74 (-0.7) | 0.18 (+0.1) |
| default, initial | -4.27 (-5.3) | -1.02 (-1.9) | -0.08 (+1.2) | -0.43 (+0.4) | 0.07 (+0.1) | 2.22 (+2.1) |
| hq, initial | -4.95 (-6.0) | -0.79 (-1.6) | -0.02 (+1.3) | -0.54 (+0.3) | 0.13 (+0.2) | 2.21 (+2.1) |

**D50**

| Run | 125 Hz | 250 Hz | 500 Hz | 1000 Hz | 2000 Hz | 4000 Hz |
|---|---|---|---|---|---|---|
| Measured | 0.36 | 0.41 | 0.30 | 0.31 | 0.37 | 0.36 |
| default, fitted | 0.30 (-1.2) | 0.28 (-2.6) | 0.29 (-0.2) | 0.29 (-0.5) | 0.31 (-1.1) | 0.37 (+0.3) |
| hq, fitted | 0.29 (-1.4) | 0.30 (-2.1) | 0.30 (-0.0) | 0.28 (-0.6) | 0.32 (-1.0) | 0.37 (+0.2) |
| default, initial | 0.19 (-3.5) | 0.28 (-2.6) | 0.35 (+1.1) | 0.32 (+0.2) | 0.35 (-0.3) | 0.47 (+2.3) |
| hq, initial | 0.17 (-3.8) | 0.30 (-2.1) | 0.36 (+1.2) | 0.32 (+0.2) | 0.36 (-0.2) | 0.47 (+2.2) |

**Ts** (s)

| Run | 125 Hz | 250 Hz | 500 Hz | 1000 Hz | 2000 Hz | 4000 Hz |
|---|---|---|---|---|---|---|
| Measured | 0.096 | 0.10 | 0.14 | 0.14 | 0.12 | 0.11 |
| default, fitted | 0.12 (+1.9) | 0.13 (+2.8) | 0.15 (+1.1) | 0.14 (+0.8) | 0.13 (+1.2) | 0.11 (+0.1) |
| hq, fitted | 0.12 (+2.4) | 0.13 (+2.6) | 0.15 (+1.1) | 0.15 (+1.0) | 0.13 (+1.2) | 0.11 (+0.1) |
| default, initial | 0.19 (+9.3) | 0.13 (+2.7) | 0.12 (-2.1) | 0.13 (-1.1) | 0.11 (-0.6) | 0.082 (-3.0) |
| hq, initial | 0.20 (+10.0) | 0.13 (+2.6) | 0.12 (-2.2) | 0.13 (-1.0) | 0.11 (-0.6) | 0.082 (-3.0) |

## Relative level between positions

Each pair's broadband level relative to the mean over pairs (SeicheCLI applies one gain to all pairs of a run, so relative levels survive). RMS difference, simulated vs measured:

- default, fitted: 0.30 dB (worst 0.55 dB)
- hq, fitted: 0.31 dB (worst 0.56 dB)
- default, initial: 0.31 dB (worst 0.67 dB)
- hq, initial: 0.31 dB (worst 0.67 dB)

## Simulated response length

Mean simulated impulse-response length against the measured T30 (spatial mean, 1 kHz): 1.94 s.

- default, fitted: 3.14 s
- hq, fitted: 3.57 s
- default, initial: 3.77 s
- hq, initial: 4.13 s

## Spectral balance (63 Hz – 16 kHz relative to 1 kHz, dB)

| Run | 63 Hz | 125 Hz | 250 Hz | 500 Hz | 1000 Hz | 2000 Hz | 4000 Hz | 8000 Hz | 16000 Hz | RMS err (63–16k) |
|---|---|---|---|---|---|---|---|---|---|---|
| Measured | -18.3 | -14.6 | -7.8 | -3.3 | +0.0 | -3.6 | +4.4 | +6.3 | +5.7 | – |
| default, fitted | -13.8 | -10.6 | -7.6 | -3.0 | +0.0 | +2.4 | +5.0 | +5.1 | +3.3 | 2.98 dB |
| hq, fitted | -14.2 | -10.8 | -7.4 | -3.0 | +0.0 | +2.4 | +5.1 | +5.2 | +3.4 | 2.87 dB |
| default, initial | -10.2 | -7.2 | -6.9 | -3.5 | +0.0 | +2.4 | +4.2 | +4.9 | +3.5 | 4.25 dB |
| hq, initial | -10.5 | -7.4 | -6.8 | -3.4 | +0.0 | +2.4 | +4.3 | +5.0 | +3.6 | 4.18 dB |

## Perceptual tail quality & decay completeness

| Run | Median tail kurtosis (Gaussian=3.0) | Median NED (Gaussian=1.0) | T30 / T20 @ 1 kHz |
|---|---|---|---|
| Measured | 3.06 | 1.00 | 1.00 |
| default, fitted | 3.19 | 0.99 | 1.00 |
| hq, fitted | 3.09 | 1.00 | 1.00 |
| default, initial | 3.26 | 0.99 | 1.00 |
| hq, initial | 3.17 | 1.00 | 1.01 |

## Order & ray-count convergence (`hq` minus `default`, mean |diff| in JND)

- fitted: T20 0.10 JND, EDT 0.22 JND, C80 0.20 JND, D50 0.16 JND, Ts 0.16 JND
- initial: T20 0.11 JND, EDT 0.11 JND, C80 0.19 JND, D50 0.17 JND, Ts 0.18 JND

## Figures

![Parameters per octave band](CR2-parameters.png)

![Energy decay curves](CR2-decays.png)
