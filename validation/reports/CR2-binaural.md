# Tier 3 Binaural & Auralization Validation: BRAS CR2 seminar room (RWTH Aachen)

Generated 2026-12-18 from Seiche `03353f5 + uncommitted src changes`.
Measured data: BRAS - Benchmark for Room Acoustical Simulation (Aspöck, Brinkmann, Ackermann, Weinzierl, Vorländer, 2020), DOI 10.14279/depositonce-6726.3, CC BY-SA 4.0 (`CR2_BRIRs.sofa`, FABIAN dummy head at MP6 across 7 head yaw angles `[-44, -30, -16, 0, 16, 30, 44]°` × 5 Genelec 8020c sources `LS3..LS7`).
Physics parity verified: `--method ray --receiver binaural --mesh-simplification off --seed 1 --air-absorption on --temperature 19.5 --humidity 41.7`, 505 triangles / 113 surfaces / 5 materials matched 100%.

> Note: BRAS BRIRs use directional Genelec 8020c studio monitors aimed at MP6, whereas Seiche models omnidirectional point sources; direct-sound ITD, head-yaw ILD slope, and diffuse late interaural coherence (`IACC_late`, `γ₀(f)`) directly reflect head & room physics.

## Binaural & Perceptual Scorecard

| Config | Render time | ITD RMSE (ms) | Early ILD RMSE (dB) | IACC_early MAE | IACC_late MAE | Low-freq Coh. MAE (125–250 Hz) | Spec. RMS 63–16k (dB) | String Quartet Bark RMS (dB) | String MR-STFT (dB) | Noise Bark RMS (dB) |
|---|---|---|---|---|---|---|---|---|---|---|
| default | cached | 0.076 | 1.89 | 0.108 | 0.101 | 0.150 | 3.14 | 2.85 | 8.05 | 2.95 |
| hq | cached | 0.077 | 1.91 | 0.113 | 0.101 | 0.150 | 3.16 | 3.16 | 8.09 | 3.01 |

## Diffuse Late Interaural Coherence `γ₀(f)` (80–750 ms)

| Source | 125 Hz | 250 Hz | 500 Hz | 1000 Hz | 2000 Hz | 4000 Hz |
|---|---|---|---|---|---|---|
| Measured (FABIAN) | +0.90 | +0.55 | -0.02 | +0.00 | -0.00 | -0.01 |
| Seiche default | +0.94 | +0.81 | +0.39 | -0.11 | +0.01 | -0.00 |
| Seiche hq | +0.94 | +0.81 | +0.39 | -0.11 | +0.01 | -0.00 |

## Direct-Sound ITD Sweep on Central Loudspeaker `LS7` (ms)

| Source | -44° | -30° | -16° | +0° | +16° | +30° | +44° |
|---|---|---|---|---|---|---|---|
| Measured (FABIAN) | -0.431 | -0.286 | -0.139 | +0.034 | +0.201 | +0.336 | +0.492 |
| Seiche default | -0.387 | -0.272 | -0.146 | -0.001 | +0.146 | +0.271 | +0.385 |
| Seiche hq | -0.385 | -0.272 | -0.146 | -0.003 | +0.147 | +0.268 | +0.384 |

## Figures

![Binaural validation](CR2-binaural.png)
