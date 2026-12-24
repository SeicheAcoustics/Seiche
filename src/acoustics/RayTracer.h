#pragma once

#include "core/Types.h"
#include "core/Material.h"
#include "Wall.h"
#include "Bvh.h"

#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <random>
#include <utility>
#include <vector>

namespace prs {

struct RayContribution {
    float delay      = 0.0f;
    float distance   = 0.0f;
    float headCosPsi = 0.0f;
    bool  hasHead    = false;
    std::array<float, NUM_FREQ_BANDS> energy = {0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f};
};

class RayTracer {
public:
    using CancelCallback = std::function<bool()>;

    std::vector<RayContribution> trace(
        const Vec3f& sourcePos,
        const Vec3f& listenerPos,
        const std::vector<Wall>& walls,
        const Bvh& bvh,
        int numRays,
        float listenerRadius = 0.35f,
        int maxBounces = 2000,
        float minEnergy = 1e-7f,
        const Vec3f* headCenter = nullptr,
        float headRadius = 0.0f,
        bool airAbsorption = true,
        const CancelCallback& isCancelled = nullptr,
        int ismMaxOrder = -1,
        const std::vector<int>* wallToPlane = nullptr,
        int totalIsmPlanes = 0,
        float temperatureC = 20.0f,
        float humidityPct = 50.0f);

    std::pair<std::vector<RayContribution>, std::vector<RayContribution>> traceStereo(
        const Vec3f& sourcePos,
        const Vec3f& leftEarPos,
        const Vec3f& rightEarPos,
        const std::vector<Wall>& walls,
        const Bvh& bvh,
        int numRays,
        float listenerRadius = 0.35f,
        int maxBounces = 2000,
        float minEnergy = 1e-7f,
        const Vec3f* headCenter = nullptr,
        float headRadius = 0.0f,
        bool airAbsorption = true,
        const CancelCallback& isCancelled = nullptr,
        int ismMaxOrder = -1,
        const std::vector<int>* wallToPlane = nullptr,
        int totalIsmPlanes = 0,
        float temperatureC = 20.0f,
        float humidityPct = 50.0f);

    // Fixes the Monte Carlo sequence: each ray's generator is seeded from (seed, ray index)
    // and contributions are returned in a canonical order, so repeated runs give identical
    // results regardless of thread scheduling. Without a seed, every trace draws a fresh one.
    void setSeed(uint32_t seed) { fixedSeed_ = seed; }

private:
    uint32_t seedForThisTrace() const;
    static std::mt19937 rayGenerator(uint32_t traceSeed, int rayIndex);
    static Vec3f randomDirectionOnSphere(std::mt19937& rng);
    static Vec3f randomCosineHemisphere(const Vec3f& normal, std::mt19937& rng);
    static Vec3f reflectDirection(const Vec3f& dir, const Vec3f& normal, float scattering,
                                  bool& outScattered, std::mt19937& rng);

    std::optional<uint32_t> fixedSeed_;
};

} // namespace prs
