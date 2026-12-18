# Seiche Acoustic Realism Validation Master Scorecard

Generated 2026-12-16 from Seiche `03353f5 + uncommitted src changes`.

## Tier 1 — Analytical & Perceptual Physics Gates: **1 / 12 PASS**

| ID | Benchmark | Status | Measured |
|---|---|---|---|
| T1.1 | Free-field anechoic frequency flatness (50 Hz – 16 kHz) | **FAIL** | max |dev| = 17.49 dB (midband ripple = 1.74 dB) |
| T1.2 | Free-field group-delay alignment & sub-sample arrival timing | **FAIL** | inter-band spread = 1.03 ms, delay err = 0.90 samples |
| T1.3 | Free-field inverse-square distance attenuation (1 m .. 8 m) | PASS | max error = 0.00 dB (levels: [0.0, -6.02, -12.04, -18.06] dB) |
| T1.4 | Octave-band decay isolation (no cross-band T20 bleeding) | **FAIL** | 4kHz T20=1.56s (Eyring 0.12s, 1150% err); 125Hz T20=1.67s (Eyring 0.16s, 918% err) |
| T1.5 | Exact Allen & Berkley shoebox ISM reflected/direct energy (order 3) | **FAIL** | refl/direct = +9.87 dB (analytical +7.71 dB, err 2.16 dB) |
| T1.6 | ISM + RT energy conservation across maxOrder = 1, 3, 6 (>120 planes) | **FAIL** | C80 spread=4.62 dB, EDT spread=19.9%, tot/dir spread=2.02 dB |
| T1.7 | Diffuse decay accuracy & full T30 tail across small/medium/large rooms | **FAIL** | worst T20 err = 8.3%, worst |T30-T20|/T20 = 10.1% |
| T1.8 | ISO 9613-1 air absorption decay rate at 2 kHz & 4 kHz | **FAIL** | m_sim(4k)=0.00056 vs ISO=0.00683 (worst err 91.9%) |
| T1.9 | Perceptual late-tail Gaussianity & echo density at default 10k rays (V=7000 m³) | **FAIL** | median kurtosis = 45.08 (Gaussian=3.0), NED = 0.13 (Gaussian=1.0) |
| T1.10 | Binaural free-field Woodworth ITD (0°..180°) & monotonic octave ILD | **FAIL** | max ITD err = 0.253 ms (90°: sim 0.908 vs ref 0.656 ms), ILD@90° 4k=10.37 dB |
| T1.11 | Binaural diffuse-field interaural coherence sinc(k·d) across octaves | **FAIL** | coherence: 125Hz=+0.62, 250Hz=+0.25, 2kHz=-0.08, 4kHz=+0.01 |
| T1.12 | Internal AcousticMetrics EDT pre-delay invariance & MeshSimplifier fidelity | **FAIL** | internal EDT=1.84s vs ISO=1.68s (9.8% err); simplifier T20 drift=1.5% |

## Tier 2 — BRAS Real-Room Omnidirectional RIRs (CR2, CR3, CR4; fitted materials)

| Scene | Config | T20 (JND) | T30 (JND) | EDT (JND) | C80 (JND) | D50 (JND) | Ts (JND) | Spec. RMS 63–16k (dB) | Tail Kurtosis | Tail NED | T30/T20 @1k |
|---|---|---|---|---|---|---|---|---|---|---|---|
| CR2 | default | 1.4 | 2.4 | 3.5 | 1.5 | 1.6 | 2.3 | 4.41 | 4.38 | 0.87 | 0.88 |
| CR2 | hq | 1.5 | 2.4 | 3.0 | 1.3 | 1.5 | 2.1 | 4.50 | 3.14 | 0.99 | 0.88 |
| CR3 | default | 5.3 | 5.5 | 3.4 | 0.9 | 1.1 | 1.5 | 4.18 | 55.11 | 0.21 | 1.02 |
| CR3 | hq | 5.2 | 5.4 | 8.0 | 2.1 | 1.7 | 3.4 | 4.27 | 7.22 | 0.73 | 1.02 |
| CR4 | default | 5.2 | 5.1 | 4.2 | 1.6 | 1.1 | 3.3 | 3.54 | 91.53 | 0.11 | 0.99 |
| CR4 | hq | 4.4 | 4.3 | 8.3 | 1.8 | 0.9 | 5.3 | 3.60 | 7.99 | 0.68 | 1.00 |

## Tier 3 — BRAS Real-Room Binaural BRIRs & Perceptual Auralizations (CR2, CR3, CR4)

| Scene | Config | ITD RMSE (ms) | Early ILD RMSE (dB) | Low-Freq Coh. MAE | IACC_late MAE | Spec. RMS 63–16k (dB) | String Bark RMS (dB) | String MR-STFT (dB) | Noise Bark RMS (dB) |
|---|---|---|---|---|---|---|---|---|---|
| CR2 | default | 0.078 | 2.69 | 0.393 | 0.074 | 1.87 | 3.33 | 8.28 | 2.39 |
| CR2 | hq | 0.077 | 2.65 | 0.072 | 0.219 | 2.61 | 2.56 | 7.99 | 2.38 |
| CR3 | default | 0.084 | 2.75 | 0.761 | 0.230 | 4.22 | 6.01 | 8.82 | 4.15 |
| CR3 | hq | 0.084 | 2.84 | 0.544 | 0.119 | 4.28 | 5.18 | 8.76 | 4.40 |
| CR4 | default | 0.076 | 2.59 | 0.677 | 0.262 | 2.78 | 4.10 | 8.83 | 3.27 |
| CR4 | hq | 0.075 | 2.52 | 0.730 | 0.237 | 2.98 | 4.24 | 9.05 | 3.49 |
