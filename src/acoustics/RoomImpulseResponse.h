#pragma once

#include "core/Material.h"
#include "ImageSourceMethod.h"
#include "RayTracer.h"

#include <array>
#include <cstdint>
#include <utility>
#include <vector>

namespace prs {

class RoomImpulseResponse {
public:
    std::array<std::vector<float>, NUM_FREQ_BANDS> computeMultiband(
        const std::vector<ImageSource>& imageSources,
        const std::vector<RayContribution>& rayContributions,
        int sampleRate,
        uint32_t seed = 1);

    // Full-spectrum (63 Hz - 16 kHz) broadband omnidirectional RIR synthesis:
    // - 24-tap Kaiser-windowed sinc fractional-delay interpolation for discrete ImageSources
    // - Smooth 4 ms Hann-bin diffuse Gaussian synthesis for RayContributions (zero crackling)
    // - Exact ISO 9613-1 high-frequency air attenuation across 8 kHz & 16 kHz
    // - Complementary Linkwitz-Riley (72 dB/oct, exact 0.00 dB partition-of-unity) reconstruction
    std::vector<float> synthesizeBroadbandOmni(
        const std::vector<ImageSource>& imageSources,
        const std::vector<RayContribution>& rayContributions,
        int sampleRate,
        bool airAbsorption = true,
        float temperatureC = 20.0f,
        float humidityPct = 50.0f,
        uint32_t seed = 1);

    // Full-spectrum binaural stereo RIR synthesis with continuous-frequency diffuse interaural
    // coherence gamma(f) = sinc(2*pi*f*d_eff/c) matching real spherical-head diffuse reverberation.
    std::pair<std::vector<float>, std::vector<float>> synthesizeBroadbandStereo(
        const std::vector<ImageSource>& isLeft,
        const std::vector<ImageSource>& isRight,
        const std::vector<RayContribution>& rayLeft,
        const std::vector<RayContribution>& rayRight,
        int sampleRate,
        bool airAbsorption = true,
        float temperatureC = 20.0f,
        float humidityPct = 50.0f,
        uint32_t seed = 1);

    float duration() const { return duration_; }

private:
    float duration_ = 0.0f;
};

} // namespace prs
