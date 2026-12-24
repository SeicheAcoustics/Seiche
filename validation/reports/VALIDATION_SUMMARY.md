# Seiche Acoustic Realism Validation Master Scorecard

Generated 2026-12-24 from Seiche `5e26041`.

## Tier 1 — Analytical & Perceptual Physics Gates: **14 / 14 PASS**

| ID | Benchmark | Status | Measured |
|---|---|---|---|
| T1.1 | Free-field anechoic frequency flatness (50 Hz – 16 kHz) | PASS | max |dev| = 0.00 dB (midband ripple = 0.00 dB) |
| T1.2 | Free-field group-delay alignment & sub-sample arrival timing | PASS | inter-band spread = 0.00 ms, delay err = 0.00 samples |
| T1.3 | Free-field inverse-square distance attenuation (1 m .. 8 m) | PASS | max error = 0.11 dB (levels: [0.0, -5.91, -11.99, -18.06] dB) |
| T1.4 | Octave-band decay isolation (no cross-band T20 bleeding) | PASS | 4kHz T20=0.49s (unif 0.48s, bleed 0.4%, Kuttruff 0.48s); 125Hz T20=0.50s (unif 0.50s, bleed 0.1%) |
| T1.5 | Exact Allen & Berkley shoebox ISM waveform & reflected/direct energy (order 3) | PASS | refl/direct = +9.66 dB (analytical +9.66 dB, err 0.00 dB), corr = 1.0000 |
| T1.6 | ISM + RT energy conservation across maxOrder = 1, 3, 6 (>120 planes) | PASS | C80 spread=0.03 dB, EDT spread=0.0%, tot/dir spread=0.01 dB |
| T1.7 | Diffuse decay accuracy & full T30 tail across small/medium/large rooms | PASS | worst T20 err = 1.4%, worst |T30-T20|/T20 = 1.7% |
| T1.8 | ISO 9613-1 air absorption across climates (20°C/50% & 20.9°C/37.5%, direct + diffuse) | PASS | m_4k(20°C/50%)=0.00671, m_4k(20.9°C/37.5%)=0.00820 (ISO 0.00860), worst decay err 4.6%, direct err 0.03 dB |
| T1.9 | Perceptual late-tail Gaussianity & echo density at default 10k rays (V=7000 m³) | PASS | median kurtosis = 3.37 (Gaussian=3.0), NED = 0.99 (Gaussian=1.0) |
| T1.10 | Binaural free-field Woodworth ITD (0°..180°) & monotonic octave ILD | PASS | max ITD err = 0.001 ms (90°: sim 0.656 vs ref 0.656 ms), ILD@90° 4k=20.07 dB |
| T1.11 | Binaural diffuse-field interaural coherence sinc(k·d) across octaves | PASS | coherence: 125Hz=+0.94, 250Hz=+0.76, 2kHz=+0.05, 4kHz=-0.01 |
| T1.12 | Internal AcousticMetrics EDT pre-delay invariance & MeshSimplifier fidelity | PASS | internal EDT=1.40s vs ISO=1.40s (0.1% err); simplifier T20 drift=0.0% |
| T1.13 | Surface reflection: specular sqrt((1-α)(1-s)) & ISM+RT scattering energy conservation | PASS | specular err=0.11 dB (s=1: -300 dB), ergodic T20 spread=2.3%, E_tot/E_dir spread=0.12 dB |
| T1.14 | Surface absorption fidelity & non-manifold T-junction material parity | PASS | T-junction leaked tris=0, reflection contrast=-8.02 dB (ref -8.02 dB, err 0.11 dB), hetero T20=0.61s (ref 0.65s, 5.5% err) |

## Tier 2 — BRAS Real-Room Omnidirectional RIRs (CR1, CR2, CR3, CR4; fitted materials)

| Scene | Config | T20 (JND) | T30 (JND) | EDT (JND) | C80 (JND) | D50 (JND) | Ts (JND) | Spec. RMS 63–16k (dB) | Tail Kurtosis | Tail NED | T30/T20 @1k |
|---|---|---|---|---|---|---|---|---|---|---|---|
| CR1 | default | 4.7 | 3.0 | 5.8 | 3.1 | 2.6 | 5.7 | 2.67 | 4.23 | 0.91 | 1.12 |
| CR1 | hq | 4.6 | 3.0 | 6.4 | 3.0 | 2.5 | 5.7 | 2.69 | 3.15 | 0.99 | 1.13 |
| CR2 | default | 1.3 | 1.1 | 1.4 | 0.9 | 1.0 | 1.3 | 2.98 | 3.19 | 0.99 | 1.00 |
| CR2 | hq | 1.3 | 1.2 | 1.6 | 1.0 | 0.9 | 1.4 | 2.87 | 3.09 | 1.00 | 1.00 |
| CR3 | default | 4.3 | 4.3 | 2.6 | 1.2 | 1.1 | 1.6 | 2.52 | 3.79 | 0.96 | 1.02 |
| CR3 | hq | 4.2 | 3.9 | 3.2 | 1.1 | 0.9 | 1.7 | 2.51 | 3.53 | 0.96 | 1.01 |
| CR4 | default | 3.2 | 2.7 | 3.0 | 1.0 | 0.8 | 2.3 | 2.24 | 3.72 | 0.96 | 0.97 |
| CR4 | hq | 2.6 | 2.3 | 3.0 | 1.1 | 0.8 | 2.5 | 2.23 | 3.41 | 0.95 | 0.98 |

## Tier 3 — BRAS Real-Room Binaural BRIRs & Perceptual Auralizations (CR1, CR2, CR3, CR4)

| Scene | Config | ITD RMSE (ms) | Early ILD RMSE (dB) | Low-Freq Coh. MAE | IACC_late MAE | Spec. RMS 63–16k (dB) | String Bark RMS (dB) | String MR-STFT (dB) | Noise Bark RMS (dB) |
|---|---|---|---|---|---|---|---|---|---|
| CR1 | default | 0.063 | 1.85 | 0.072 | 0.070 | 2.76 | 3.56 | 9.06 | 3.28 |
| CR1 | hq | 0.062 | 1.81 | 0.073 | 0.071 | 2.75 | 3.42 | 8.65 | 3.28 |
| CR2 | default | 0.076 | 1.89 | 0.150 | 0.101 | 3.14 | 2.85 | 8.05 | 2.95 |
| CR2 | hq | 0.077 | 1.91 | 0.150 | 0.101 | 3.16 | 3.16 | 8.09 | 3.01 |
| CR3 | default | 0.055 | 1.55 | 0.070 | 0.063 | 3.44 | 4.92 | 8.99 | 3.86 |
| CR3 | hq | 0.055 | 1.58 | 0.071 | 0.065 | 3.45 | 4.67 | 8.98 | 3.87 |
| CR4 | default | 0.059 | 1.45 | 0.081 | 0.078 | 2.73 | 3.81 | 8.91 | 3.45 |
| CR4 | hq | 0.059 | 1.46 | 0.079 | 0.077 | 2.74 | 3.98 | 8.84 | 3.50 |

## Independent Lab — Aalto Arni Variable Acoustics (4 held-out panel configs, 250 Hz – 4 kHz, 2-endpoint calibrated)

| Config | T20 (JND) | T30 (JND) | EDT (JND) | C80 (JND) | D50 (JND) | Ts (JND) | Midband T20 r | Midband T20 MAE | Tail Kurtosis | Tail NED |
|---|---|---|---|---|---|---|---|---|---|---|
| default | 3.1 | 4.0 | 2.5 | 1.0 | 0.7 | 0.4 | 0.9451 | 0.113 s | 4.01 | 0.96 |
| hq | 3.4 | 3.9 | 2.3 | 0.9 | 0.6 | 0.4 | 0.9247 | 0.120 s | 3.67 | 0.98 |
