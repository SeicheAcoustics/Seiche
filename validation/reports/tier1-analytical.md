# Tier 1: Analytical & Perceptual Physics Validation

Generated 2026-12-18 from Seiche `03353f5 + uncommitted src changes` in 8.8 s.
**Score: 14 / 14 gates passing.**

| ID | Benchmark | Status | Measured | Gate |
|---|---|---|---|---|
| T1.1 | Free-field anechoic frequency flatness (50 Hz – 16 kHz) | PASS | max |dev| = 0.00 dB (midband ripple = 0.00 dB) | max |dev| <= 0.75 dB over 50 Hz – 16 kHz |
| T1.2 | Free-field group-delay alignment & sub-sample arrival timing | PASS | inter-band spread = 0.00 ms, delay err = 0.00 samples | spread <= 0.25 ms, delay err <= 0.30 samples |
| T1.3 | Free-field inverse-square distance attenuation (1 m .. 8 m) | PASS | max error = 0.11 dB (levels: [0.0, -5.91, -11.99, -18.06] dB) | max error <= 0.20 dB vs -6.02 dB/doubling |
| T1.4 | Octave-band decay isolation (no cross-band T20 bleeding) | PASS | 4kHz T20=0.49s (unif 0.48s, bleed 0.4%, Kuttruff 0.48s); 125Hz T20=0.50s (unif 0.50s, bleed 0.1%) | 4 kHz bleed <= 10% (Kuttruff err <= 15%), 125 Hz bleed <= 12% |
| T1.5 | Exact Allen & Berkley shoebox ISM waveform & reflected/direct energy (order 3) | PASS | refl/direct = +9.66 dB (analytical +9.66 dB, err 0.00 dB), corr = 1.0000 | energy error <= 0.25 dB and waveform correlation >= 0.995 |
| T1.6 | ISM + RT energy conservation across maxOrder = 1, 3, 6 (>120 planes) | PASS | C80 spread=0.03 dB, EDT spread=0.0%, tot/dir spread=0.01 dB | C80 spread <= 0.9 dB, EDT spread <= 10%, energy spread <= 0.5 dB |
| T1.7 | Diffuse decay accuracy & full T30 tail across small/medium/large rooms | PASS | worst T20 err = 1.4%, worst |T30-T20|/T20 = 1.7% | T20 err <= 10% vs Eyring, |T30 - T20|/T20 <= 7% |
| T1.8 | ISO 9613-1 air absorption across climates (20°C/50% & 20.9°C/37.5%, direct + diffuse) | PASS | m_4k(20°C/50%)=0.00671, m_4k(20.9°C/37.5%)=0.00820 (ISO 0.00860), worst decay err 4.6%, direct err 0.03 dB | diffuse m err <= 12% across 2/4/8 kHz & climates, direct 20 m err <= 0.20 dB |
| T1.9 | Perceptual late-tail Gaussianity & echo density at default 10k rays (V=7000 m³) | PASS | median kurtosis = 3.37 (Gaussian=3.0), NED = 0.99 (Gaussian=1.0) | kurtosis <= 5.0 and NED >= 0.85 at 10,000 rays |
| T1.10 | Binaural free-field Woodworth ITD (0°..180°) & monotonic octave ILD | PASS | max ITD err = 0.001 ms (90°: sim 0.656 vs ref 0.656 ms), ILD@90° 4k=20.07 dB | max ITD err <= 0.060 ms vs Woodworth, monotonic ILD >= 8 dB at 4 kHz |
| T1.11 | Binaural diffuse-field interaural coherence sinc(k·d) across octaves | PASS | coherence: 125Hz=+0.94, 250Hz=+0.76, 2kHz=+0.05, 4kHz=-0.01 | 125 Hz >= 0.70, 250 Hz >= 0.45, |2–4 kHz| <= 0.30 |
| T1.12 | Internal AcousticMetrics EDT pre-delay invariance & MeshSimplifier fidelity | PASS | internal EDT=1.40s vs ISO=1.40s (0.1% err); simplifier T20 drift=0.0% | EDT pre-delay error <= 8%, simplifier T20 drift <= 5% |
| T1.13 | Surface reflection: specular sqrt((1-α)(1-s)) & ISM+RT scattering energy conservation | PASS | specular err=0.11 dB (s=1: -300 dB), ergodic T20 spread=2.3%, E_tot/E_dir spread=0.12 dB | specular err <= 0.15 dB, s=1 <= -60 dB, ergodic T20 spread <= 5%, E spread <= 0.40 dB |
| T1.14 | Surface absorption fidelity & non-manifold T-junction material parity | PASS | T-junction leaked tris=0, reflection contrast=-8.02 dB (ref -8.02 dB, err 0.11 dB), hetero T20=0.61s (ref 0.65s, 5.5% err) | 0 leaked tris, reflection err <= 0.25 dB, heterogeneous T20 err <= 10% |

## Detailed Diagnostics

### T1.1: Free-field anechoic frequency flatness (50 Hz – 16 kHz) (PASS)

- **Measured:** max |dev| = 0.00 dB (midband ripple = 0.00 dB)
- **Criterion:** max |dev| <= 0.75 dB over 50 Hz – 16 kHz
```json
{
  "max_deviation_db_50_16k": 0.002,
  "midband_ptp_db": 0.002,
  "spectrum_rel_1k_db": {
    "31Hz": -0.0,
    "63Hz": -0.0,
    "125Hz": -0.0,
    "250Hz": -0.0,
    "500Hz": -0.0,
    "1000Hz": -0.0,
    "2000Hz": -0.0,
    "4000Hz": -0.0,
    "8000Hz": -0.0,
    "16000Hz": -0.0
  }
}
```

### T1.2: Free-field group-delay alignment & sub-sample arrival timing (PASS)

- **Measured:** inter-band spread = 0.00 ms, delay err = 0.00 samples
- **Criterion:** spread <= 0.25 ms, delay err <= 0.30 samples
```json
{
  "group_delay_spread_ms_125_8k": 0.0,
  "band_timing_offset_ms": {
    "125Hz": -0.0,
    "250Hz": -0.0,
    "500Hz": -0.0,
    "1000Hz": -0.0,
    "2000Hz": 0.0,
    "4000Hz": 0.0,
    "8000Hz": -0.0
  },
  "max_fractional_delay_error_samples": 0.0
}
```

### T1.3: Free-field inverse-square distance attenuation (1 m .. 8 m) (PASS)

- **Measured:** max error = 0.11 dB (levels: [0.0, -5.91, -11.99, -18.06] dB)
- **Criterion:** max error <= 0.20 dB vs -6.02 dB/doubling
```json
{
  "relative_levels_db": [
    0.0,
    -5.912,
    -11.994,
    -18.063
  ],
  "expected_db": [
    -0.0,
    -6.021,
    -12.041,
    -18.062
  ],
  "max_error_db": 0.108
}
```

### T1.4: Octave-band decay isolation (no cross-band T20 bleeding) (PASS)

- **Measured:** 4kHz T20=0.49s (unif 0.48s, bleed 0.4%, Kuttruff 0.48s); 125Hz T20=0.50s (unif 0.50s, bleed 0.1%)
- **Criterion:** 4 kHz bleed <= 10% (Kuttruff err <= 15%), 125 Hz bleed <= 12%
```json
{
  "simulated_T20_s": {
    "125": 0.496,
    "250": 1.053,
    "500": 2.195,
    "1000": 2.303,
    "2000": 1.129,
    "4000": 0.486
  },
  "kuttruff_T60_s": {
    "125": 0.545,
    "250": 1.108,
    "500": 2.308,
    "1000": 2.308,
    "2000": 1.108,
    "4000": 0.48
  },
  "uniform_ref_125Hz_s": 0.496,
  "uniform_ref_4000Hz_s": 0.485,
  "bleed_rel_125Hz": 0.0006,
  "bleed_rel_4000Hz": 0.0035,
  "kuttruff_err_4000Hz": 0.0133
}
```

### T1.5: Exact Allen & Berkley shoebox ISM waveform & reflected/direct energy (order 3) (PASS)

- **Measured:** refl/direct = +9.66 dB (analytical +9.66 dB, err 0.00 dB), corr = 1.0000
- **Criterion:** energy error <= 0.25 dB and waveform correlation >= 0.995
```json
{
  "expected_image_count": 63,
  "analytical_refl_to_direct_db": 9.66,
  "simulated_refl_to_direct_db": 9.659,
  "error_db": 0.0,
  "waveform_correlation": 1.0
}
```

### T1.6: ISM + RT energy conservation across maxOrder = 1, 3, 6 (>120 planes) (PASS)

- **Measured:** C80 spread=0.03 dB, EDT spread=0.0%, tot/dir spread=0.01 dB
- **Criterion:** C80 spread <= 0.9 dB, EDT spread <= 10%, energy spread <= 0.5 dB
```json
{
  "C80_1kHz_db": {
    "1": -0.7885651905674582,
    "3": -0.8172514752232631,
    "6": -0.8172514752232631
  },
  "EDT_1kHz_s": {
    "1": 1.4811765979967397,
    "3": 1.4818382996588166,
    "6": 1.4818382996588166
  },
  "T20_1kHz_s": {
    "1": 1.6818675420856297,
    "3": 1.681877300506819,
    "6": 1.681877300506819
  },
  "tot_to_direct_db": {
    "1": 12.41430599327768,
    "3": 12.420654782695593,
    "6": 12.420654782695593
  }
}
```

### T1.7: Diffuse decay accuracy & full T30 tail across small/medium/large rooms (PASS)

- **Measured:** worst T20 err = 1.4%, worst |T30-T20|/T20 = 1.7%
- **Criterion:** T20 err <= 10% vs Eyring, |T30 - T20|/T20 <= 7%
```json
{
  "small_reverb": {
    "eyring_s": 1.248,
    "T20_s": 1.258,
    "T30_s": 1.254,
    "T20_rel_err": 0.008,
    "T30_vs_T20_rel_diff": 0.004
  },
  "medium_room": {
    "eyring_s": 0.719,
    "T20_s": 0.729,
    "T30_s": 0.742,
    "T20_rel_err": 0.014,
    "T30_vs_T20_rel_diff": 0.017
  },
  "large_hall": {
    "eyring_s": 2.493,
    "T20_s": 2.522,
    "T30_s": 2.55,
    "T20_rel_err": 0.012,
    "T30_vs_T20_rel_diff": 0.011
  }
}
```

### T1.8: ISO 9613-1 air absorption across climates (20°C/50% & 20.9°C/37.5%, direct + diffuse) (PASS)

- **Measured:** m_4k(20°C/50%)=0.00671, m_4k(20.9°C/37.5%)=0.00820 (ISO 0.00860), worst decay err 4.6%, direct err 0.03 dB
- **Criterion:** diffuse m err <= 12% across 2/4/8 kHz & climates, direct 20 m err <= 0.20 dB
```json
{
  "estimated_m_np_per_m": {
    "std_20C_50RH_2000Hz": 0.00235,
    "std_20C_50RH_4000Hz": 0.00671,
    "dry_20.9C_37.5RH_2000Hz": 0.00268,
    "dry_20.9C_37.5RH_4000Hz": 0.0082,
    "dry_20.9C_37.5RH_8000Hz": 0.02992
  },
  "iso9613_m_np_per_m": {
    "std_20C_50RH_2000Hz": 0.00228,
    "std_20C_50RH_4000Hz": 0.00683,
    "dry_20.9C_37.5RH_2000Hz": 0.00264,
    "dry_20.9C_37.5RH_4000Hz": 0.0086,
    "dry_20.9C_37.5RH_8000Hz": 0.03065
  },
  "rel_errors": {
    "std_20C_50RH_2000Hz": 0.03,
    "std_20C_50RH_4000Hz": 0.018,
    "dry_20.9C_37.5RH_2000Hz": 0.013,
    "dry_20.9C_37.5RH_4000Hz": 0.046,
    "dry_20.9C_37.5RH_8000Hz": 0.024
  },
  "direct_20m_abs_err_db": {
    "4000Hz": 0.016,
    "8000Hz": 0.033
  }
}
```

### T1.9: Perceptual late-tail Gaussianity & echo density at default 10k rays (V=7000 m³) (PASS)

- **Measured:** median kurtosis = 3.37 (Gaussian=3.0), NED = 0.99 (Gaussian=1.0)
- **Criterion:** kurtosis <= 5.0 and NED >= 0.85 at 10,000 rays
```json
{
  "window_kurtoses": [
    4.0,
    2.93,
    3.71,
    4.04,
    3.09,
    3.07,
    3.62,
    3.18,
    3.37
  ],
  "window_neds": [
    0.944,
    1.024,
    0.981,
    0.933,
    1.008,
    1.033,
    0.978,
    1.001,
    0.994
  ],
  "median_kurtosis": 3.37,
  "median_ned": 0.994
}
```

### T1.10: Binaural free-field Woodworth ITD (0°..180°) & monotonic octave ILD (PASS)

- **Measured:** max ITD err = 0.001 ms (90°: sim 0.656 vs ref 0.656 ms), ILD@90° 4k=20.07 dB
- **Criterion:** max ITD err <= 0.060 ms vs Woodworth, monotonic ILD >= 8 dB at 4 kHz
```json
{
  "itd_sim_ms": {
    "0": 0.0,
    "15": 0.133,
    "30": 0.261,
    "45": 0.381,
    "60": 0.488,
    "75": 0.58,
    "90": 0.656,
    "120": 0.488,
    "150": 0.261,
    "180": 0.0
  },
  "itd_woodworth_ms": {
    "0": 0.0,
    "15": 0.133,
    "30": 0.261,
    "45": 0.381,
    "60": 0.488,
    "75": 0.58,
    "90": 0.656,
    "120": 0.488,
    "150": 0.261,
    "180": 0.0
  },
  "itd_abs_err_ms": {
    "0": 0.0,
    "15": 0.0,
    "30": 0.0,
    "45": 0.0,
    "60": 0.001,
    "75": 0.001,
    "90": 0.0,
    "120": 0.001,
    "150": 0.0,
    "180": 0.0
  },
  "ild_90deg_db": {
    "125": 0.84,
    "250": 2.32,
    "500": 5.59,
    "1000": 10.37,
    "2000": 15.58,
    "4000": 20.07
  }
}
```

### T1.11: Binaural diffuse-field interaural coherence sinc(k·d) across octaves (PASS)

- **Measured:** coherence: 125Hz=+0.94, 250Hz=+0.76, 2kHz=+0.05, 4kHz=-0.01
- **Criterion:** 125 Hz >= 0.70, 250 Hz >= 0.45, |2–4 kHz| <= 0.30
```json
{
  "zero_lag_interaural_coherence_late": {
    "125": 0.941,
    "250": 0.759,
    "500": 0.407,
    "1000": -0.095,
    "2000": 0.054,
    "4000": -0.008
  }
}
```

### T1.12: Internal AcousticMetrics EDT pre-delay invariance & MeshSimplifier fidelity (PASS)

- **Measured:** internal EDT=1.40s vs ISO=1.40s (0.1% err); simplifier T20 drift=0.0%
- **Criterion:** EDT pre-delay error <= 8%, simplifier T20 drift <= 5%
```json
{
  "off": {
    "internal_EDT_s": 1.402,
    "iso3382_EDT_s": 1.401,
    "internal_T20_s": 1.584
  },
  "on": {
    "internal_EDT_s": 1.244,
    "iso3382_EDT_s": 1.242,
    "internal_T20_s": 1.584
  },
  "edt_rel_err": 0.001,
  "simplifier_t20_rel_drift": 0.0
}
```

### T1.13: Surface reflection: specular sqrt((1-α)(1-s)) & ISM+RT scattering energy conservation (PASS)

- **Measured:** specular err=0.11 dB (s=1: -300 dB), ergodic T20 spread=2.3%, E_tot/E_dir spread=0.12 dB
- **Criterion:** specular err <= 0.15 dB, s=1 <= -60 dB, ergodic T20 spread <= 5%, E spread <= 0.40 dB
```json
{
  "specular_abs_err_db": {
    "s=0.0": 0.11,
    "s=0.3": 0.11,
    "s=0.7": 0.11
  },
  "specular_at_s1_db": -299.8,
  "full_T20_s": {
    "s=0.0": 1.02,
    "s=0.3": 0.932,
    "s=0.7": 0.932,
    "s=1.0": 0.954
  },
  "full_tot_to_direct_db": {
    "s=0.0": 13.194,
    "s=0.3": 13.285,
    "s=0.7": 13.307,
    "s=1.0": 13.311
  },
  "t20_rel_spread": 0.0234,
  "energy_spread_db": 0.117
}
```

### T1.14: Surface absorption fidelity & non-manifold T-junction material parity (PASS)

- **Measured:** T-junction leaked tris=0, reflection contrast=-8.02 dB (ref -8.02 dB, err 0.11 dB), hetero T20=0.61s (ref 0.65s, 5.5% err)
- **Criterion:** 0 leaked tris, reflection err <= 0.25 dB, heterogeneous T20 err <= 10%
```json
{
  "expected_tris_by_material": {
    "mat_low_abs": 2,
    "mat_high_abs": 2,
    "mat_baffle": 2,
    "mat_wall": 12,
    "mat_ceil": 2
  },
  "cli_tris_by_material": {
    "mat_low_abs": 2,
    "mat_high_abs": 2,
    "mat_baffle": 2,
    "mat_wall": 12,
    "mat_ceil": 2
  },
  "leaked_tris": 0,
  "floor_low_abs_db": -9.874,
  "floor_high_abs_db": -17.893,
  "expected_low_abs_db": -9.765,
  "expected_high_abs_db": -17.782,
  "max_reflection_err_db": 0.111,
  "heterogeneous_T20_s": 0.613,
  "heterogeneous_ref_T60_s": 0.648,
  "heterogeneous_rel_err": 0.0545
}
```
