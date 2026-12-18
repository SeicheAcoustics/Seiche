#pragma once

#include "core/Types.h"

#include <cstdint>
#include <optional>

namespace prs {

enum class RenderMethod {
    RayTracing,
    DG_2D,
    DG_3D,
};

// Binaural: spherical-head diffraction & Woodworth creeping-wave ITD with diffuse sinc(k*d) coherence.
// Omni: one point at the listener with no head, comparable to a measurement microphone.
enum class ReceiverModel {
    Binaural,
    Omni,
};

struct RenderOptions {
    RenderMethod method = RenderMethod::RayTracing;
    int maxOrder = DEFAULT_MAX_ORDER;
    int nRays = DEFAULT_N_RAYS;
    float scattering = DEFAULT_SCATTERING;
    bool airAbsorption = true;
    float temperatureC = 20.0f;
    float humidityPercent = 50.0f;
    int sampleRate = DEFAULT_SAMPLE_RATE;
    bool sampleRateOverridden = false;
    int dgPolyOrder = 3;
    float dgMaxFrequency = 1000.0f;
    ReceiverModel receiverModel = ReceiverModel::Binaural;
    bool simplifyDenseMeshes = true;
    std::optional<uint32_t> rayTracerSeed;
};

} // namespace prs
