"""ISO 3382-1 room acoustic parameters per frequency band, computed with pyfar and pyrato.

Measured and simulated impulse responses go through the same code. Measured responses get
Lundeby's noise truncation and compensation (as the ITA toolbox that produced the BRAS
reference values does); simulated responses are noise-free, so they use plain Schroeder
integration.
"""

from __future__ import annotations

import math
import sys
import warnings

import numpy as np
import pyfar as pf
import pyrato

PARAMETERS = ("T20", "T30", "EDT", "C50", "C80", "D50", "Ts")

#: Just noticeable differences, ISO 3382-1:2009 table A.1 (5 % for T20/T30 by convention).
JND = {
    "T20": ("relative", 0.05),
    "T30": ("relative", 0.05),
    "EDT": ("relative", 0.05),
    "C50": ("absolute_db", 1.0),
    "C80": ("absolute_db", 1.0),
    "D50": ("absolute", 0.05),
    "Ts": ("absolute_s", 0.010),
}

ISO_START_THRESHOLD_DB = 20
#: Butterworth order of the band filters: the IEC 61260 minimum for third octaves. Higher
#: orders (pyfar's default is 14) ring long enough at low frequencies to move energy out of
#: the early window: against the BRAS/ITA reference values, order 14 gave C80 errors of 5.5 dB
#: at 100 Hz, order 6 gives 3.3 dB (and < 0.3 dB from 315 Hz up).
FILTER_ORDER = 6


def band_signals(impulse_response: np.ndarray, sample_rate: int, num_fractions: int,
                 frequency_range: tuple[float, float]) -> tuple[pf.Signal, np.ndarray]:
    """Fractional-octave band signals (energy-preserving IEC 61260 Butterworth bank)."""
    signal = pf.Signal(impulse_response, sample_rate)
    bands = pf.dsp.filter.fractional_octave_bands(signal, num_fractions, frequency_range=frequency_range,
                                                  order=FILTER_ORDER)
    if hasattr(pf, "constants"):
        nominal = pf.constants.fractional_octave_frequencies_nominal(num_fractions, frequency_range)
    else:
        nominal, _ = pf.dsp.filter.fractional_octave_frequencies(num_fractions, frequency_range)
    return pf.Signal(bands.time.reshape(len(nominal), -1), sample_rate), np.asarray(nominal)


def energy_decay_curves(bands: pf.Signal, measured: bool) -> pf.TimeData:
    """EDC per band, each shifted to its own ISO 3382 start (−20 dB) and normalised."""
    if measured:
        with warnings.catch_warnings():
            warnings.simplefilter("ignore")
            return pyrato.edc.energy_decay_curve_lundeby(
                bands, time_shift=True, channel_independent=True, normalize=True)
    starts = np.atleast_1d(pf.dsp.find_impulse_response_start(bands, threshold=ISO_START_THRESHOLD_DB))
    length = bands.n_samples
    edc = np.zeros((bands.cshape[0], length))
    for band, start in enumerate(starts.astype(int)):
        energy = bands.time[band, start:] ** 2
        decay = np.cumsum(energy[::-1])[::-1]
        edc[band, : len(decay)] = decay / decay[0] if decay[0] > 0 else np.nan
    return pf.TimeData(edc, np.arange(length) / bands.sampling_rate)


def band_parameters(impulse_response: np.ndarray, sample_rate: int, num_fractions: int,
                    frequency_range: tuple[float, float], measured: bool) -> dict:
    """{"bands_hz": [...], "T20": [...], ...} with NaN where a parameter can't be estimated."""
    bands, nominal = band_signals(impulse_response, sample_rate, num_fractions, frequency_range)
    edc = energy_decay_curves(bands, measured)
    # Lundeby can fail on a band (no usable decay above the noise): its EDC is all NaN, and pyrato
    # raises on it, so such bands are left out of the estimate and reported as NaN.
    estimable = ~np.all(np.isnan(edc.time), axis=-1)
    if not estimable.all():
        print(f"warning: no energy decay could be estimated in the {nominal[~estimable].tolist()} Hz "
              "band(s) of a response; their parameters are NaN", file=sys.stderr)
    estimable_edc = pf.TimeData(edc.time[estimable], edc.times)
    with warnings.catch_warnings():
        warnings.simplefilter("ignore")
        values = {
            "T20": pyrato.parameters.reverberation_time_linear_regression(estimable_edc, "T20"),
            "T30": pyrato.parameters.reverberation_time_linear_regression(estimable_edc, "T30"),
            "EDT": pyrato.parameters.reverberation_time_linear_regression(estimable_edc, "EDT"),
            "C50": pyrato.parameters.clarity(estimable_edc, 50),
            "C80": pyrato.parameters.clarity(estimable_edc, 80),
            "D50": pyrato.parameters.definition(estimable_edc, 50),
            "Ts": pyrato.parameters.center_time(estimable_edc),
        }
    result = {"bands_hz": nominal.tolist()}
    for name, value in values.items():
        per_band = np.full(len(nominal), np.nan)
        per_band[estimable] = np.ravel(np.asarray(value, dtype=float))
        result[name] = per_band.tolist()
    result["edc_db"] = (10 * np.log10(np.maximum(edc.time, 1e-30))).tolist()
    result["edc_sample_rate"] = sample_rate
    return result


def direct_sound_arrival_s(impulse_response: np.ndarray, sample_rate: int) -> float:
    """Broadband ISO 3382 start: first sample within 20 dB of the maximum."""
    start = pf.dsp.find_impulse_response_start(pf.Signal(impulse_response, sample_rate),
                                               threshold=ISO_START_THRESHOLD_DB)
    return float(np.ravel(start)[0]) / sample_rate


def level_db(impulse_response: np.ndarray) -> float:
    return float(10 * np.log10(np.sum(np.asarray(impulse_response, dtype=float) ** 2)))


FULL_SPECTRUM_BANDS_HZ = (63, 125, 250, 500, 1000, 2000, 4000, 8000, 16000)


def spectral_profile_rel_1k_db(impulse_response: np.ndarray, sample_rate: int,
                               bands_hz: tuple[int, ...] = FULL_SPECTRUM_BANDS_HZ) -> dict[str, float]:
    """Octave-band energy (FFT power integrated over [fc/sqrt(2), fc*sqrt(2)]) relative to 1 kHz, in dB."""
    x = np.asarray(impulse_response, dtype=float)
    n_fft = max(65536, 1 << (len(x) - 1).bit_length())
    power = np.abs(np.fft.rfft(x, n=n_fft)) ** 2
    freqs = np.fft.rfftfreq(n_fft, 1.0 / sample_rate)
    sqrt2 = math.sqrt(2.0)

    def band_db(fc: float) -> float:
        hi = min(fc * sqrt2, 0.495 * sample_rate)
        lo = fc / sqrt2
        mask = (freqs >= lo) & (freqs < hi)
        return 10.0 * math.log10(max(float(np.sum(power[mask])), 1e-30))

    ref = band_db(1000.0)
    return {str(fc): round(band_db(float(fc)) - ref, 3) for fc in bands_hz}


def normalized_echo_density(segment: np.ndarray, sample_rate: int, win_ms: float = 20.0) -> float:
    """Abel & Huang (2006) Normalized Echo Density (~1.0 for Gaussian diffuse tail, <<1 for sparse clicks)."""
    half = max(1, int(0.5 * win_ms * 1e-3 * sample_rate))
    n = len(segment)
    if n < 2 * half + 1:
        return 0.0
    erfc_1_sqrt2 = math.erfc(1.0 / math.sqrt(2.0))
    centers = np.linspace(half, n - half - 1, min(50, n - 2 * half), dtype=int)
    vals = []
    for c_idx in centers:
        w = segment[c_idx - half : c_idx + half + 1]
        sigma = float(np.sqrt(np.mean(w ** 2)))
        if sigma < 1e-12:
            continue
        vals.append(float(np.mean(np.abs(w) > sigma)) / erfc_1_sqrt2)
    return float(np.median(vals)) if vals else 0.0


def tail_texture_metrics(impulse_response: np.ndarray, sample_rate: int,
                         arrival_s: float, t20_1k_s: float) -> dict[str, float]:
    """Late-tail Gaussianity (kurtosis ~3.0) and Normalized Echo Density (~1.0) after mixing time."""
    x = np.asarray(impulse_response, dtype=float)
    t_ref = t20_1k_s if (np.isfinite(t20_1k_s) and t20_1k_s > 0.3) else 1.2
    t_start = arrival_s + 0.20
    t_end = min(len(x) / sample_rate, arrival_s + min(1.10, 0.55 * t_ref))
    if t_end - t_start < 0.12:
        return {"kurtosis": float("nan"), "ned": float("nan")}

    win_s = 0.08
    kurtoses, neds = [], []
    t = t_start
    while t + win_s <= t_end + 1e-9:
        seg = x[int(t * sample_rate) : int((t + win_s) * sample_rate)]
        std = float(np.std(seg))
        if len(seg) >= 64 and std > 1e-9:
            kurtoses.append(float(np.mean((seg / std) ** 4)))
            neds.append(normalized_echo_density(seg, sample_rate, win_ms=20.0))
        t += win_s

    return {
        "kurtosis": float(np.median(kurtoses)) if kurtoses else float("nan"),
        "ned": float(np.median(neds)) if neds else float("nan"),
    }


def error_in_jnd(parameter: str, simulated: np.ndarray, measured: np.ndarray) -> np.ndarray:
    kind, jnd = JND[parameter]
    simulated, measured = np.asarray(simulated, float), np.asarray(measured, float)
    if kind == "relative":
        return (simulated - measured) / measured / jnd
    return (simulated - measured) / jnd
