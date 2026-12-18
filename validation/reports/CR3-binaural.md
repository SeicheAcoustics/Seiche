# Tier 3 Binaural & Auralization Validation: BRAS CR3 chamber music hall (Konzerthaus Berlin)

Generated 2026-12-18 from Seiche `03353f5 + uncommitted src changes`.
Measured data: BRAS - Benchmark for Room Acoustical Simulation (Aspöck, Brinkmann, Ackermann, Weinzierl, Vorländer, 2020), DOI 10.14279/depositonce-6726.3, CC BY-SA 4.0 (`CR3_BRIRs.sofa`, FABIAN dummy head at MP6 across 7 head yaw angles `[-44, -30, -16, 0, 16, 30, 44]°` × 5 Genelec 8020c sources `LS3..LS7`).
Physics parity verified: `--method ray --receiver binaural --mesh-simplification off --seed 1 --air-absorption on --temperature 22.4 --humidity 40.9`, 2593 triangles / 939 surfaces / 7 materials matched 100%.

> Note: BRAS BRIRs use directional Genelec 8020c studio monitors aimed at MP6, whereas Seiche models omnidirectional point sources; direct-sound ITD, head-yaw ILD slope, and diffuse late interaural coherence (`IACC_late`, `γ₀(f)`) directly reflect head & room physics.

## Binaural & Perceptual Scorecard

| Config | Render time | ITD RMSE (ms) | Early ILD RMSE (dB) | IACC_early MAE | IACC_late MAE | Low-freq Coh. MAE (125–250 Hz) | Spec. RMS 63–16k (dB) | String Quartet Bark RMS (dB) | String MR-STFT (dB) | Noise Bark RMS (dB) |
|---|---|---|---|---|---|---|---|---|---|---|
| default | cached | 0.055 | 1.55 | 0.132 | 0.063 | 0.070 | 3.44 | 4.92 | 8.99 | 3.86 |
| hq | cached | 0.055 | 1.58 | 0.131 | 0.065 | 0.071 | 3.45 | 4.67 | 8.98 | 3.87 |

## Diffuse Late Interaural Coherence `γ₀(f)` (80–750 ms)

| Source | 125 Hz | 250 Hz | 500 Hz | 1000 Hz | 2000 Hz | 4000 Hz |
|---|---|---|---|---|---|---|
| Measured (FABIAN) | +0.93 | +0.69 | +0.05 | -0.02 | +0.01 | +0.01 |
| Seiche default | +0.95 | +0.81 | +0.40 | -0.10 | +0.02 | +0.00 |
| Seiche hq | +0.95 | +0.82 | +0.41 | -0.10 | +0.01 | +0.00 |

## Direct-Sound ITD Sweep on Central Loudspeaker `LS7` (ms)

| Source | -44° | -30° | -16° | +0° | +16° | +30° | +44° |
|---|---|---|---|---|---|---|---|
| Measured (FABIAN) | -0.421 | -0.282 | -0.146 | +0.016 | +0.181 | +0.317 | +0.463 |
| Seiche default | -0.377 | -0.264 | -0.142 | +0.000 | +0.142 | +0.264 | +0.377 |
| Seiche hq | -0.378 | -0.266 | -0.136 | +0.003 | +0.143 | +0.255 | +0.374 |

## Figures

![Binaural validation](CR3-binaural.png)
