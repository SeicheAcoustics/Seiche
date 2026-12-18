#pragma once

#include "core/Types.h"

#include <algorithm>
#include <cmath>

namespace prs {
namespace BinauralHead {

constexpr float HEAD_RADIUS_M = 0.0875f;
// Effective ear-to-ear acoustic diffraction distance around a human head (Lindevald & Benade 1986: ~2.5 * a).
constexpr float DIFFUSE_COHERENCE_DISTANCE_M = 0.22f;

// Signed arrival time offset relative to head center for a plane/spherical wave arriving at angle psi
// from the outward ear axis (cosPsi = +1 facing ear, 0 median plane, -1 shadowed opposite side).
// Yields exact Woodworth spherical-head ITD = (a / c) * (sin(theta) + theta).
inline float woodworthDelayOffset(float cosPsi,
                                  float headRadius = HEAD_RADIUS_M,
                                  float soundSpeed = SPEED_OF_SOUND) {
    const float c = std::clamp(cosPsi, -1.0f, 1.0f);
    if (c >= 0.0f) {
        return -(headRadius / soundSpeed) * c;
    }
    const float psi = std::acos(c);
    const float creepAngle = psi - 0.5f * static_cast<float>(M_PI);
    return (headRadius / soundSpeed) * std::max(0.0f, creepAngle);
}

// Diffuse-field-equalized Brown & Duda (1998) analytical spherical-head diffraction amplitude gain.
// Captures both ipsilateral high-frequency baffle pressure boost and contralateral head shadowing,
// normalized so the spherical diffuse-field power integral E[G^2] equals 1.0 at every frequency.
inline float sphericalHeadGain(float freqHz,
                               float cosPsi,
                               float headRadius = HEAD_RADIUS_M,
                               float soundSpeed = SPEED_OF_SOUND) {
    const float c = std::clamp(cosPsi, -1.0f, 1.0f);
    constexpr float kAlphaMin = 0.12f;
    constexpr float kC0 = 1.0f + 0.5f * kAlphaMin; // 1.06
    constexpr float kC1 = 1.0f - 0.5f * kAlphaMin; // 0.94
    constexpr float kDiffuseMeanAlphaSq = kC0 * kC0 + (kC1 * kC1) / 3.0f;

    const float f0 = soundSpeed / (2.0f * static_cast<float>(M_PI) * std::max(headRadius, 1e-3f));
    const float r = freqHz / f0;
    const float r2 = r * r;
    const float alpha = kC0 + kC1 * c;
    const float num = 1.0f + (alpha * alpha) * r2;
    const float den = 1.0f + kDiffuseMeanAlphaSq * r2;
    return std::sqrt(std::max(1e-8f, num / den));
}

// Theoretical 3D diffuse-field interaural coherence gamma(f) = sin(k * d_eff) / (k * d_eff).
inline float diffuseInterauralCoherence(float freqHz,
                                        float soundSpeed = SPEED_OF_SOUND) {
    const float x = 2.0f * static_cast<float>(M_PI) * freqHz * DIFFUSE_COHERENCE_DISTANCE_M / soundSpeed;
    if (std::abs(x) < 1e-4f)
        return 1.0f;
    return std::clamp(std::sin(x) / x, -1.0f, 1.0f);
}

} // namespace BinauralHead
} // namespace prs
