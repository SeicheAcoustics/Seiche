# Tier 3 Binaural & Auralization Validation: BRAS CR4 auditorium (Auditorium Maximum, TU Berlin)

Generated 2026-12-18 from Seiche `03353f5 + uncommitted src changes`.
Measured data: BRAS - Benchmark for Room Acoustical Simulation (Aspöck, Brinkmann, Ackermann, Weinzierl, Vorländer, 2020), DOI 10.14279/depositonce-6726.3, CC BY-SA 4.0 (`CR4_BRIRs.sofa`, FABIAN dummy head at MP6 across 7 head yaw angles `[-44, -30, -16, 0, 16, 30, 44]°` × 5 Genelec 8020c sources `LS3..LS7`).
Physics parity verified: `--method ray --receiver binaural --mesh-simplification off --seed 1 --air-absorption on --temperature 20.9 --humidity 37.5`, 5154 triangles / 1475 surfaces / 8 materials matched 100%.

> Note: BRAS BRIRs use directional Genelec 8020c studio monitors aimed at MP6, whereas Seiche models omnidirectional point sources; direct-sound ITD, head-yaw ILD slope, and diffuse late interaural coherence (`IACC_late`, `γ₀(f)`) directly reflect head & room physics.

## Binaural & Perceptual Scorecard

| Config | Render time | ITD RMSE (ms) | Early ILD RMSE (dB) | IACC_early MAE | IACC_late MAE | Low-freq Coh. MAE (125–250 Hz) | Spec. RMS 63–16k (dB) | String Quartet Bark RMS (dB) | String MR-STFT (dB) | Noise Bark RMS (dB) |
|---|---|---|---|---|---|---|---|---|---|---|
| default | cached | 0.059 | 1.45 | 0.213 | 0.078 | 0.081 | 2.73 | 3.81 | 8.91 | 3.45 |
| hq | cached | 0.059 | 1.46 | 0.187 | 0.077 | 0.079 | 2.74 | 3.98 | 8.84 | 3.50 |

## Diffuse Late Interaural Coherence `γ₀(f)` (80–750 ms)

| Source | 125 Hz | 250 Hz | 500 Hz | 1000 Hz | 2000 Hz | 4000 Hz |
|---|---|---|---|---|---|---|
| Measured (FABIAN) | +0.91 | +0.69 | +0.21 | +0.10 | +0.00 | +0.03 |
| Seiche default | +0.95 | +0.81 | +0.39 | -0.11 | +0.01 | -0.00 |
| Seiche hq | +0.94 | +0.81 | +0.39 | -0.11 | +0.01 | +0.00 |

## Direct-Sound ITD Sweep on Central Loudspeaker `LS7` (ms)

| Source | -44° | -30° | -16° | +0° | +16° | +30° | +44° |
|---|---|---|---|---|---|---|---|
| Measured (FABIAN) | -0.431 | -0.281 | -0.137 | +0.018 | +0.181 | +0.319 | +0.463 |
| Seiche default | -0.361 | -0.252 | -0.139 | -0.003 | +0.140 | +0.254 | +0.366 |
| Seiche hq | -0.360 | -0.254 | -0.142 | -0.007 | +0.142 | +0.251 | +0.373 |

## Figures

![Binaural validation](CR4-binaural.png)
