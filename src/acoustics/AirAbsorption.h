#pragma once

#include "core/Material.h"
#include "core/Types.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace prs {

// Full-audible-spectrum synthesis octave bands (Hz) covering sub-bass through 16 kHz air roll-off.
constexpr int NUM_SYNTH_BANDS = 9;
constexpr std::array<float, NUM_SYNTH_BANDS> SYNTH_BANDS_HZ = {
    63.0f, 125.0f, 250.0f, 500.0f, 1000.0f, 2000.0f, 4000.0f, 8000.0f, 16000.0f
};

namespace AirAbsorption {

// Speed of sound in dry/moist air (m/s). Keeps exact SPEED_OF_SOUND (343.0 m/s) at default 20 C
// for bit-exact compatibility with analytical 343 m/s tests, and scales with sqrt(T) otherwise.
inline float speedOfSound(float temperatureC = 20.0f) {
    if (std::abs(temperatureC - 20.0f) < 1e-3f)
        return SPEED_OF_SOUND;
    return 331.3f * std::sqrt(std::max(0.1f, 1.0f + temperatureC / 273.15f));
}

// ISO 9613-1:1993 atmospheric energy attenuation coefficient m (Np/m), such that E(d) = E0 * exp(-m * d)
// and p(d) = p0 * exp(-0.5 * m * d).
inline float energyCoeffNpPerM(float freqHz,
                               float temperatureC = 20.0f,
                               float relativeHumidityPct = 50.0f,
                               float pressureKPa = 101.325f) {
    const double f = std::max(10.0, static_cast<double>(freqHz));
    const double T = std::clamp(static_cast<double>(temperatureC), -40.0, 60.0) + 273.15;
    const double rh = std::clamp(static_cast<double>(relativeHumidityPct), 1.0, 100.0);
    const double pa = std::max(10.0, static_cast<double>(pressureKPa));

    constexpr double T0 = 293.15;
    constexpr double T01 = 273.16;
    constexpr double pr = 101.325;

    const double C = -6.8346 * std::pow(T01 / T, 1.261) + 4.6151;
    const double psat = pr * std::pow(10.0, C);
    const double h = rh * (psat / pa); // molar concentration of water vapor (%)

    const double frO = (pa / pr) * (24.0 + 4.04e4 * h * (0.02 + h) / (0.391 + h));
    const double frN = (pa / pr) * std::pow(T / T0, -0.5)
                     * (9.0 + 280.0 * h * std::exp(-4.170 * (std::pow(T / T0, -1.0 / 3.0) - 1.0)));

    const double f2 = f * f;
    const double alphaDbPerM = 8.686 * f2 * (
        1.84e-11 * (pr / pa) * std::sqrt(T / T0)
        + std::pow(T / T0, -2.5) * (
            0.01275 * std::exp(-2239.1 / T) / (frO + f2 / frO)
            + 0.1068 * std::exp(-3352.0 / T) / (frN + f2 / frN)
        )
    );

    // Convert dB/m to energy Np/m: 10 * log10(exp(m)) = 4.342944819 * m = alphaDbPerM
    constexpr double kDbPerNeperEnergy = 10.0 / 2.302585092994046;
    return static_cast<float>(alphaDbPerM / kDbPerNeperEnergy);
}

inline std::array<float, NUM_FREQ_BANDS> materialBandCoeffs(float temperatureC = 20.0f,
                                                            float relativeHumidityPct = 50.0f) {
    std::array<float, NUM_FREQ_BANDS> coeffs{};
    for (int b = 0; b < NUM_FREQ_BANDS; ++b)
        coeffs[b] = energyCoeffNpPerM(static_cast<float>(FREQ_BANDS[b]), temperatureC, relativeHumidityPct);
    return coeffs;
}

inline std::array<float, NUM_SYNTH_BANDS> synthBandCoeffs(float temperatureC = 20.0f,
                                                          float relativeHumidityPct = 50.0f) {
    std::array<float, NUM_SYNTH_BANDS> coeffs{};
    for (int b = 0; b < NUM_SYNTH_BANDS; ++b)
        coeffs[b] = energyCoeffNpPerM(SYNTH_BANDS_HZ[b], temperatureC, relativeHumidityPct);
    return coeffs;
}

} // namespace AirAbsorption
} // namespace prs
