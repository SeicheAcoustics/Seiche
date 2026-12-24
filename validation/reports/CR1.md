# Seiche vs measurement: BRAS CR1 coupled rooms (laboratory & reverberation chamber, RWTH Aachen)

Generated 2026-12-24 by `validation/compare.py` from Seiche 5e26041.
Measured data: BRAS - Benchmark for Room Acoustical Simulation (Aspöck, Brinkmann, Ackermann, Weinzierl, Vorländer, 2020), DOI 10.14279/depositonce-6726.3, CC BY-SA 4.0. Figures and tables are derived from it under the same licence.

## Setup

- Room: CR1 coupled rooms (laboratory & reverberation chamber, RWTH Aachen); model volume 227.64 m³ (documented 226.0 m³), 332 triangles, 103 Seiche surfaces, 8 open edges. Two coupled rooms (122 m³ reverberation chamber + 104 m³ damped laboratory) joined by a door opened to 30.4° (DoorAngle3). LS1 is in the reverberation chamber and LS2, MP3, MP4 are in the laboratory (LS1 → MP4 is non-line-of-sight).
- Measurements: RWTH dodecahedron (omnidirectional) and B&K 4134 microphone, 4 source/microphone pairs, 18.2 °C / 47.6 % RH.
- Materials: BRAS third-octave data reduced to Seiche's octave bands; octave absorption = mean of the three third octaves; scalar scattering = mean of the third octaves 100-5000 Hz.
- SeicheCLI flags for every run: `--method ray --receiver omni --mesh-simplification off --seed 1 --air-absorption on --temperature 18.2 --humidity 47.6`; **default** adds `--max-order 3 --n-rays 10000`; **hq** adds `--max-order 6 --n-rays 200000`.
- Physics parity verified: 100% OBJ `usemtl` → Seiche surface triangle/area match, exact BRAS 6-band surface absorption & per-material scattering, and ISO 9613-1 air absorption at 18.2 °C / 47.6 % RH.
- Analysis: `validation/metrics.py` (pyfar 6th-order octave filters, pyrato EDC; Lundeby compensation for the measured responses). Errors are on the spatial mean over all pairs; JND per ISO 3382-1 (T20/T30/EDT 5 %, C50/C80 1 dB, D50 0.05, Ts 10 ms).

## Gates

*BRAS does not publish ITA-toolbox reference parameter tables for CR1 (analysis code is gated on CR2–CR4).*

**Direct-sound arrival**, simulated minus measured (gate 1 ms): worst 1.70 ms, **fail**.

| Pair | Distance (m) | Geometric (ms) | Measured − geometric (ms) | Simulated − measured (ms) |
|---|---|---|---|---|
| LS1 MP3 | 4.00 | 11.68 | -0.14 | +0.11 |
| LS2 MP3 | 3.06 | 8.93 | -0.14 | +0.11 |
| LS1 MP4 | 6.55 | 19.16 | +0.00 | +1.70 |
| LS2 MP4 | 3.97 | 11.61 | +0.05 | -0.09 |

## Summary: mean |error| over the six octave bands, in JND

| Run | Render time | T20 | T30 | EDT | C50 | C80 | D50 | Ts |
|---|---|---|---|---|---|---|---|---|
| default, fitted | cached | 4.7 | 3.0 | 5.8 | 2.8 | 3.1 | 2.6 | 5.7 |
| hq, fitted | cached | 4.6 | 3.0 | 6.4 | 2.6 | 3.0 | 2.5 | 5.7 |
| default, initial | cached | 6.2 | 7.7 | 5.6 | 2.9 | 3.1 | 2.8 | 4.8 |
| hq, initial | cached | 6.1 | 7.6 | 5.6 | 2.9 | 3.2 | 2.8 | 4.7 |

## Per band

Values are spatial means; simulated rows show the error in JND in brackets.

**T20** (s)

| Run | 125 Hz | 250 Hz | 500 Hz | 1000 Hz | 2000 Hz | 4000 Hz |
|---|---|---|---|---|---|---|
| Measured | 3.64 | 3.34 | 2.74 | 2.93 | 2.57 | 1.61 |
| default, fitted | 5.82 (+12.0) | 4.31 (+5.9) | 3.16 (+3.1) | 3.20 (+1.8) | 2.86 (+2.2) | 1.88 (+3.3) |
| hq, fitted | 5.80 (+11.9) | 4.28 (+5.7) | 3.11 (+2.7) | 3.19 (+1.8) | 2.83 (+2.0) | 1.89 (+3.4) |
| default, initial | 3.13 (-2.8) | 2.48 (-5.2) | 2.07 (-4.9) | 1.69 (-8.4) | 1.40 (-9.1) | 1.05 (-7.0) |
| hq, initial | 3.11 (-2.9) | 2.49 (-5.1) | 2.10 (-4.7) | 1.73 (-8.2) | 1.42 (-8.9) | 1.07 (-6.7) |

**T30** (s)

| Run | 125 Hz | 250 Hz | 500 Hz | 1000 Hz | 2000 Hz | 4000 Hz |
|---|---|---|---|---|---|---|
| Measured | 4.35 | 3.90 | 3.18 | 3.45 | 2.95 | 1.89 |
| default, fitted | 5.87 (+7.0) | 4.63 (+3.7) | 3.53 (+2.2) | 3.60 (+0.9) | 3.19 (+1.6) | 2.16 (+2.8) |
| hq, fitted | 5.81 (+6.7) | 4.62 (+3.7) | 3.55 (+2.3) | 3.60 (+0.9) | 3.22 (+1.8) | 2.15 (+2.7) |
| default, initial | 3.07 (-5.9) | 2.53 (-7.0) | 2.18 (-6.3) | 1.83 (-9.4) | 1.54 (-9.6) | 1.14 (-7.9) |
| hq, initial | 3.07 (-5.9) | 2.54 (-6.9) | 2.18 (-6.3) | 1.83 (-9.4) | 1.54 (-9.6) | 1.15 (-7.8) |

**EDT** (s)

| Run | 125 Hz | 250 Hz | 500 Hz | 1000 Hz | 2000 Hz | 4000 Hz |
|---|---|---|---|---|---|---|
| Measured | 2.32 | 2.25 | 1.90 | 2.18 | 1.99 | 1.45 |
| default, fitted | 3.89 (+13.5) | 3.10 (+7.6) | 2.44 (+5.6) | 2.53 (+3.2) | 2.24 (+2.4) | 1.64 (+2.7) |
| hq, fitted | 3.91 (+13.7) | 3.16 (+8.1) | 2.52 (+6.4) | 2.62 (+4.0) | 2.30 (+3.0) | 1.67 (+3.0) |
| default, initial | 3.44 (+9.6) | 2.66 (+3.7) | 2.08 (+1.9) | 1.59 (-5.5) | 1.27 (-7.3) | 1.01 (-6.0) |
| hq, initial | 3.42 (+9.5) | 2.65 (+3.6) | 2.08 (+1.9) | 1.63 (-5.1) | 1.29 (-7.1) | 1.00 (-6.2) |

**C50** (dB)

| Run | 125 Hz | 250 Hz | 500 Hz | 1000 Hz | 2000 Hz | 4000 Hz |
|---|---|---|---|---|---|---|
| Measured | -2.84 | -0.60 | -0.67 | -2.04 | -0.41 | -0.00 |
| default, fitted | -6.16 (-3.3) | -4.86 (-4.3) | -3.78 (-3.1) | -3.86 (-1.8) | -3.01 (-2.6) | -1.44 (-1.4) |
| hq, fitted | -5.90 (-3.1) | -5.02 (-4.4) | -3.61 (-2.9) | -3.73 (-1.7) | -2.83 (-2.4) | -1.26 (-1.3) |
| default, initial | -7.99 (-5.1) | -6.76 (-6.2) | -4.74 (-4.1) | -2.63 (-0.6) | -0.62 (-0.2) | 1.43 (+1.4) |
| hq, initial | -7.93 (-5.1) | -6.89 (-6.3) | -4.54 (-3.9) | -2.49 (-0.4) | -0.34 (+0.1) | 1.68 (+1.7) |

**C80** (dB)

| Run | 125 Hz | 250 Hz | 500 Hz | 1000 Hz | 2000 Hz | 4000 Hz |
|---|---|---|---|---|---|---|
| Measured | 1.32 | 2.68 | 2.50 | 0.67 | 2.23 | 2.91 |
| default, fitted | -3.26 (-4.6) | -1.95 (-4.6) | -0.57 (-3.1) | -1.05 (-1.7) | -0.43 (-2.7) | 1.16 (-1.7) |
| hq, fitted | -3.01 (-4.3) | -2.02 (-4.7) | -0.49 (-3.0) | -0.97 (-1.6) | -0.30 (-2.5) | 1.35 (-1.6) |
| default, initial | -4.90 (-6.2) | -3.84 (-6.5) | -1.49 (-4.0) | 0.31 (-0.4) | 2.28 (+0.0) | 4.46 (+1.5) |
| hq, initial | -4.90 (-6.2) | -3.90 (-6.6) | -1.45 (-3.9) | 0.40 (-0.3) | 2.50 (+0.3) | 4.77 (+1.9) |

**D50**

| Run | 125 Hz | 250 Hz | 500 Hz | 1000 Hz | 2000 Hz | 4000 Hz |
|---|---|---|---|---|---|---|
| Measured | 0.35 | 0.48 | 0.47 | 0.40 | 0.48 | 0.50 |
| default, fitted | 0.22 (-2.7) | 0.27 (-4.2) | 0.32 (-2.9) | 0.31 (-1.8) | 0.35 (-2.6) | 0.42 (-1.5) |
| hq, fitted | 0.23 (-2.5) | 0.26 (-4.4) | 0.33 (-2.8) | 0.32 (-1.7) | 0.36 (-2.4) | 0.43 (-1.4) |
| default, initial | 0.14 (-4.2) | 0.18 (-6.0) | 0.27 (-4.1) | 0.36 (-0.9) | 0.47 (-0.3) | 0.58 (+1.5) |
| hq, initial | 0.14 (-4.1) | 0.17 (-6.1) | 0.27 (-4.0) | 0.37 (-0.7) | 0.48 (+0.0) | 0.59 (+1.8) |

**Ts** (s)

| Run | 125 Hz | 250 Hz | 500 Hz | 1000 Hz | 2000 Hz | 4000 Hz |
|---|---|---|---|---|---|---|
| Measured | 0.16 | 0.16 | 0.14 | 0.16 | 0.13 | 0.095 |
| default, fitted | 0.30 (+14.3) | 0.23 (+7.8) | 0.18 (+3.9) | 0.18 (+2.6) | 0.16 (+3.4) | 0.12 (+2.0) |
| hq, fitted | 0.30 (+14.1) | 0.24 (+8.0) | 0.18 (+4.0) | 0.18 (+2.7) | 0.16 (+3.5) | 0.11 (+2.0) |
| default, initial | 0.27 (+10.9) | 0.21 (+5.5) | 0.16 (+1.9) | 0.12 (-3.9) | 0.090 (-3.6) | 0.066 (-2.9) |
| hq, initial | 0.26 (+10.5) | 0.21 (+5.5) | 0.15 (+1.8) | 0.12 (-4.0) | 0.090 (-3.6) | 0.065 (-3.0) |

## Relative level between positions

Each pair's broadband level relative to the mean over pairs (SeicheCLI applies one gain to all pairs of a run, so relative levels survive). RMS difference, simulated vs measured:

- default, fitted: 1.34 dB (worst 1.94 dB)
- hq, fitted: 1.29 dB (worst 1.86 dB)
- default, initial: 1.06 dB (worst 1.17 dB)
- hq, initial: 0.97 dB (worst 1.06 dB)

## Simulated response length

Mean simulated impulse-response length against the measured T30 (spatial mean, 1 kHz): 3.45 s.

- default, fitted: 9.97 s
- hq, fitted: 11.45 s
- default, initial: 4.56 s
- hq, initial: 4.71 s

## Spectral balance (63 Hz – 16 kHz relative to 1 kHz, dB)

| Run | 63 Hz | 125 Hz | 250 Hz | 500 Hz | 1000 Hz | 2000 Hz | 4000 Hz | 8000 Hz | 16000 Hz | RMS err (63–16k) |
|---|---|---|---|---|---|---|---|---|---|---|
| Measured | -12.0 | -11.4 | -6.4 | -3.3 | +0.0 | -2.6 | +4.4 | +6.7 | +7.0 | – |
| default, fitted | -10.3 | -7.7 | -6.1 | -3.4 | +0.0 | +3.0 | +4.9 | +5.2 | +3.3 | 2.67 dB |
| hq, fitted | -10.4 | -7.4 | -6.1 | -3.5 | +0.0 | +3.0 | +4.9 | +5.3 | +3.4 | 2.69 dB |
| default, initial | -7.0 | -4.2 | -2.7 | -1.3 | +0.0 | +1.8 | +3.3 | +4.4 | +3.2 | 3.87 dB |
| hq, initial | -6.9 | -4.0 | -2.7 | -1.3 | +0.0 | +1.9 | +3.3 | +4.5 | +3.3 | 3.90 dB |

## Perceptual tail quality & decay completeness

| Run | Median tail kurtosis (Gaussian=3.0) | Median NED (Gaussian=1.0) | T30 / T20 @ 1 kHz |
|---|---|---|---|
| Measured | 3.03 | 1.01 | 1.18 |
| default, fitted | 4.23 | 0.91 | 1.12 |
| hq, fitted | 3.15 | 0.99 | 1.13 |
| default, initial | 3.17 | 0.99 | 1.08 |
| hq, initial | 3.05 | 1.01 | 1.06 |

## Order & ray-count convergence (`hq` minus `default`, mean |diff| in JND)

- fitted: T20 0.15 JND, EDT 0.47 JND, C80 0.13 JND, D50 0.15 JND, Ts 0.13 JND
- initial: T20 0.31 JND, EDT 0.23 JND, C80 0.12 JND, D50 0.16 JND, Ts 0.12 JND

## Figures

![Parameters per octave band](CR1-parameters.png)

![Energy decay curves](CR1-decays.png)
