# Tier 3 Binaural & Auralization Validation: BRAS CR1 coupled rooms (laboratory & reverberation chamber, RWTH Aachen)

Generated 2026-12-24 from Seiche `5e26041`.
Measured data: BRAS - Benchmark for Room Acoustical Simulation (Aspöck, Brinkmann, Ackermann, Weinzierl, Vorländer, 2020), DOI 10.14279/depositonce-6726.3, CC BY-SA 4.0 (`CR1_BRIRs.sofa`, FABIAN dummy head across 7 head yaw angles `[-44, -30, -16, 0, 16, 30, 44]°` × 2 sources `['LS1', 'LS2']`).
Physics parity verified: `--method ray --receiver binaural --mesh-simplification off --seed 1 --air-absorption on --temperature 18.2 --humidity 47.6`, 332 triangles / 103 surfaces / 4 materials matched 100%.

> Note: BRAS BRIRs use directional Genelec 8020c studio monitors aimed at MP6, whereas Seiche models omnidirectional point sources; direct-sound ITD, head-yaw ILD slope, and diffuse late interaural coherence (`IACC_late`, `γ₀(f)`) directly reflect head & room physics.

## Binaural & Perceptual Scorecard

| Config | Render time | ITD RMSE (ms) | Early ILD RMSE (dB) | IACC_early MAE | IACC_late MAE | Low-freq Coh. MAE (125–250 Hz) | Spec. RMS 63–16k (dB) | String Quartet Bark RMS (dB) | String MR-STFT (dB) | Noise Bark RMS (dB) |
|---|---|---|---|---|---|---|---|---|---|---|
| default | cached | 0.063 | 1.85 | 0.103 | 0.070 | 0.072 | 2.76 | 3.56 | 9.06 | 3.28 |
| hq | cached | 0.062 | 1.81 | 0.110 | 0.071 | 0.073 | 2.75 | 3.42 | 8.65 | 3.28 |

## Diffuse Late Interaural Coherence `γ₀(f)` (80–750 ms)

| Source | 125 Hz | 250 Hz | 500 Hz | 1000 Hz | 2000 Hz | 4000 Hz |
|---|---|---|---|---|---|---|
| Measured (FABIAN) | +0.91 | +0.70 | -0.02 | -0.04 | +0.01 | +0.01 |
| Seiche default | +0.94 | +0.81 | +0.40 | -0.12 | +0.01 | +0.01 |
| Seiche hq | +0.94 | +0.81 | +0.40 | -0.13 | +0.01 | +0.01 |

## Direct-Sound ITD Sweep on `LS2` (ms)

| Source | -44° | -30° | -16° | +0° | +16° | +30° | +44° |
|---|---|---|---|---|---|---|---|
| Measured (FABIAN) | -0.441 | -0.298 | -0.149 | +0.024 | +0.194 | +0.337 | +0.473 |
| Seiche default | -0.395 | -0.276 | -0.153 | +0.004 | +0.156 | +0.283 | +0.385 |
| Seiche hq | -0.394 | -0.276 | -0.152 | +0.004 | +0.154 | +0.282 | +0.387 |

## Figures

![Binaural validation](CR1-binaural.png)
