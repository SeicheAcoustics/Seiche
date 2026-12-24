#include <algorithm>
#include <cmath>
#include <limits>
#include <random>

#ifdef _OPENMP
#include <omp.h>
#endif

#include "RayTracer.h"
#include "AirAbsorption.h"
#include "BinauralHead.h"
#include "ImageSourceMethod.h"
#include "rendering/RayPicking.h"

namespace prs {

namespace {

// Safety cap on propagation distance (~15 s at 343 m/s) so lossless enclosures terminate cleanly.
constexpr float MAX_PROPAGATION_TIME_S = 15.0f;

inline bool allBelowThreshold(const std::array<float, NUM_FREQ_BANDS>& energy, float threshold) {
    for (float e : energy)
        if (e > threshold) return false;
    return true;
}

inline Vec3f unitNormalOf(const Wall& w) {
    const Vec3f& n = w.triangle.normal;
    float n2 = n.squaredNorm();
    if (std::abs(n2 - 1.0f) <= 1e-4f)
        return n;
    return (n2 > 1e-16f) ? (n / std::sqrt(n2)) : Vec3f(0.0f, 0.0f, 1.0f);
}

inline void recordOmniOrSingleEarHit(
    const Vec3f& rayOrigin,
    const Vec3f& rayDir,
    float maxSegDist,
    float totalDist,
    const std::array<float, NUM_FREQ_BANDS>& energy,
    const Vec3f& receiverPos,
    float receiverRadius,
    float rayEnergyScale,
    bool airAbsorption,
    const std::array<float, NUM_FREQ_BANDS>& airCoeffs,
    float soundSpeed,
    const Vec3f* headCenter,
    float headRadius,
    std::vector<RayContribution>& out)
{
    Vec3f toReceiver = receiverPos - rayOrigin;
    float tCenter = toReceiver.dot(rayDir);
    if (tCenter <= 1e-4f || tCenter > maxSegDist)
        return;

    float perpDistSq = toReceiver.squaredNorm() - tCenter * tCenter;
    if (perpDistSq > receiverRadius * receiverRadius)
        return;

    float detDist = totalDist + tCenter;
    float delayOffset = 0.0f;
    float cosPsi = 0.0f;
    bool hasHead = false;
    std::array<float, NUM_FREQ_BANDS> headPowerGain;
    headPowerGain.fill(1.0f);

    if (headRadius > 0.0f && headCenter != nullptr) {
        Vec3f earOffset = receiverPos - *headCenter;
        float earOffsetLen = earOffset.norm();
        if (earOffsetLen > 1e-5f) {
            Vec3f earNormal = earOffset / earOffsetLen;
            cosPsi = std::clamp((-rayDir).dot(earNormal), -1.0f, 1.0f);
            hasHead = true;
            delayOffset = BinauralHead::woodworthDelayOffset(cosPsi, headRadius, soundSpeed);
            for (int b = 0; b < NUM_FREQ_BANDS; ++b) {
                float g = BinauralHead::sphericalHeadGain(
                    static_cast<float>(FREQ_BANDS[b]), cosPsi, headRadius, soundSpeed);
                headPowerGain[b] = g * g;
            }
        }
    }

    RayContribution rc;
    rc.delay = std::max(0.0f, detDist / soundSpeed + delayOffset);
    rc.distance = detDist;
    rc.headCosPsi = cosPsi;
    rc.hasHead = hasHead;
    for (int b = 0; b < NUM_FREQ_BANDS; ++b) {
        float airFactor = airAbsorption ? std::exp(-airCoeffs[b] * tCenter) : 1.0f;
        rc.energy[b] = energy[b] * rayEnergyScale * airFactor * headPowerGain[b];
    }
    out.push_back(rc);
}

// Centered single-sphere binaural detection: projects one ray crossing at headCenter onto both
// ears using exact incoming direction -rayDir, eliminating dual-sphere overlap distortion.
inline void recordCenteredBinauralHit(
    const Vec3f& rayOrigin,
    const Vec3f& rayDir,
    float maxSegDist,
    float totalDist,
    const std::array<float, NUM_FREQ_BANDS>& energy,
    const Vec3f& headCenter,
    const Vec3f& rightAxis,
    float receiverRadius,
    float headRadius,
    float rayEnergyScale,
    bool airAbsorption,
    const std::array<float, NUM_FREQ_BANDS>& airCoeffs,
    float soundSpeed,
    std::vector<RayContribution>& outLeft,
    std::vector<RayContribution>& outRight)
{
    Vec3f toCenter = headCenter - rayOrigin;
    float tCenter = toCenter.dot(rayDir);
    if (tCenter <= 1e-4f || tCenter > maxSegDist)
        return;

    float perpDistSq = toCenter.squaredNorm() - tCenter * tCenter;
    if (perpDistSq > receiverRadius * receiverRadius)
        return;

    const float detDist = totalDist + tCenter;
    const float baseDelay = detDist / soundSpeed;
    const float cosPsiRight = std::clamp((-rayDir).dot(rightAxis), -1.0f, 1.0f);
    const float cosPsiLeft  = -cosPsiRight;

    RayContribution rcL, rcR;
    rcL.delay = std::max(0.0f, baseDelay + BinauralHead::woodworthDelayOffset(cosPsiLeft, headRadius, soundSpeed));
    rcR.delay = std::max(0.0f, baseDelay + BinauralHead::woodworthDelayOffset(cosPsiRight, headRadius, soundSpeed));
    rcL.distance = detDist;
    rcR.distance = detDist;
    rcL.headCosPsi = cosPsiLeft;
    rcR.headCosPsi = cosPsiRight;
    rcL.hasHead = true;
    rcR.hasHead = true;

    for (int b = 0; b < NUM_FREQ_BANDS; ++b) {
        const float freq = static_cast<float>(FREQ_BANDS[b]);
        const float airFactor = airAbsorption ? std::exp(-airCoeffs[b] * tCenter) : 1.0f;
        const float baseE = energy[b] * rayEnergyScale * airFactor;
        const float gL = BinauralHead::sphericalHeadGain(freq, cosPsiLeft, headRadius, soundSpeed);
        const float gR = BinauralHead::sphericalHeadGain(freq, cosPsiRight, headRadius, soundSpeed);
        rcL.energy[b] = baseE * (gL * gL);
        rcR.energy[b] = baseE * (gR * gR);
    }

    outLeft.push_back(rcL);
    outRight.push_back(rcR);
}

void sortContributionsCanonically(std::vector<RayContribution>& contributions) {
    std::sort(contributions.begin(), contributions.end(),
              [](const RayContribution& a, const RayContribution& b) {
                  if (a.delay != b.delay) return a.delay < b.delay;
                  return a.energy < b.energy;
              });
}

// Exact path-partition check matching ImageSourceMethod::compute:
// a purely specular path of order k is covered by ISM iff max(p_1..p_k) < activePlaneLimitForOrder(k).
inline bool isSegmentCoveredByIsm(
    int bounce,
    int ismMaxOrder,
    bool pureSpecularValidPlanes,
    int maxPlaneOnPath,
    const std::vector<int>* wallToPlane,
    int totalIsmPlanes)
{
    if (ismMaxOrder < 0)
        return false;
    if (bounce == 0)
        return true;
    if (!pureSpecularValidPlanes || bounce > ismMaxOrder)
        return false;
    if (wallToPlane != nullptr) {
        return maxPlaneOnPath >= 0 &&
               maxPlaneOnPath < ImageSourceMethod::activePlaneLimitForOrder(bounce, totalIsmPlanes);
    }
    return true;
}

inline void updateIsmPathState(
    bool& pureSpecularValidPlanes,
    int& prevPlaneId,
    int& maxPlaneOnPath,
    int bounceOrderAfterHit,
    int ismMaxOrder,
    bool scatteredThisBounce,
    int wallIdx,
    const std::vector<int>* wallToPlane)
{
    if (!pureSpecularValidPlanes)
        return;
    if (scatteredThisBounce || bounceOrderAfterHit > ismMaxOrder) {
        pureSpecularValidPlanes = false;
        return;
    }
    if (wallToPlane != nullptr) {
        if (wallIdx < 0 || wallIdx >= static_cast<int>(wallToPlane->size())) {
            pureSpecularValidPlanes = false;
            return;
        }
        const int pid = (*wallToPlane)[wallIdx];
        if (pid < 0 || pid == prevPlaneId) {
            pureSpecularValidPlanes = false;
            return;
        }
        prevPlaneId = pid;
        maxPlaneOnPath = std::max(maxPlaneOnPath, pid);
    }
}

} // namespace

std::vector<RayContribution> RayTracer::trace(
    const Vec3f& sourcePos,
    const Vec3f& listenerPos,
    const std::vector<Wall>& walls,
    const Bvh& bvh,
    int numRays,
    float listenerRadius,
    int maxBounces,
    float minEnergy,
    const Vec3f* headCenter,
    float headRadius,
    bool airAbsorption,
    const CancelCallback& isCancelled,
    int ismMaxOrder,
    const std::vector<int>* wallToPlane,
    int totalIsmPlanes,
    float temperatureC,
    float humidityPct)
{
    std::vector<RayContribution> contributions;
    if (numRays <= 0 || listenerRadius <= 0.0f)
        return contributions;

    const bool useBvh = !bvh.empty();
    const float soundSpeed = AirAbsorption::speedOfSound(temperatureC);
    const float maxDist = MAX_PROPAGATION_TIME_S * soundSpeed;
    const auto airCoeffs = AirAbsorption::materialBandCoeffs(temperatureC, humidityPct);

    // Exact Monte Carlo spherical-detector normalization:
    // P(hit at dist d) = pi*R^2 / (4*pi*d^2) = R^2 / (4*d^2), so multiplying each hit by
    // 4 / (N * R^2) yields expected detected energy = energy / d^2, matching ISM's (1/d)^2.
    const float rayEnergyScale = 4.0f / (static_cast<float>(numRays) * listenerRadius * listenerRadius);

    std::array<float, NUM_FREQ_BANDS> initEnergy;
    initEnergy.fill(1.0f);

    const uint32_t traceSeed = seedForThisTrace();

    auto traceOneRay = [&](int rayIndex, std::vector<RayContribution>& out) {
        std::mt19937 rng = rayGenerator(traceSeed, rayIndex);
        Vec3f rayOrigin = sourcePos;
        Vec3f rayDir    = randomDirectionOnSphere(rng);
        auto energy     = initEnergy;
        float totalDist = 0.0f;
        bool pureSpecularValidPlanes = (ismMaxOrder >= 0);
        int prevPlaneId = -1;
        int maxPlaneOnPath = -1;

        for (int bounce = 0; bounce < maxBounces && totalDist < maxDist && !allBelowThreshold(energy, minEnergy); ++bounce) {
            int wallIdx = -1;
            float wallT = std::numeric_limits<float>::max();

            if (useBvh) {
                auto hit = bvh.closestHit(rayOrigin, rayDir);
                wallIdx = hit.wallIndex;
                wallT = hit.t;
            } else {
                for (int i = 0; i < static_cast<int>(walls.size()); ++i) {
                    auto t = RayPicking::rayTriangleIntersect(rayOrigin, rayDir, walls[i].triangle);
                    if (t && *t > 1e-4f && *t < wallT) {
                        wallT = *t;
                        wallIdx = i;
                    }
                }
            }

            const bool recordThisSegment = !isSegmentCoveredByIsm(
                bounce, ismMaxOrder, pureSpecularValidPlanes, maxPlaneOnPath, wallToPlane, totalIsmPlanes);
            if (recordThisSegment) {
                recordOmniOrSingleEarHit(rayOrigin, rayDir, wallT, totalDist, energy,
                                         listenerPos, listenerRadius, rayEnergyScale,
                                         airAbsorption, airCoeffs, soundSpeed,
                                         headCenter, headRadius, out);
            }

            if (wallIdx < 0)
                break;

            totalDist += wallT;
            Vec3f hitPoint = rayOrigin + rayDir * wallT;
            for (int b = 0; b < NUM_FREQ_BANDS; ++b) {
                energy[b] *= std::max(0.0f, 1.0f - walls[wallIdx].absorption[b]);
                if (airAbsorption)
                    energy[b] *= std::exp(-airCoeffs[b] * wallT);
            }

            Vec3f n = unitNormalOf(walls[wallIdx]);
            if (rayDir.dot(n) > 0.0f) n = -n;
            bool scatteredThisBounce = false;
            rayDir = reflectDirection(rayDir, n, walls[wallIdx].scattering, scatteredThisBounce, rng);
            updateIsmPathState(pureSpecularValidPlanes, prevPlaneId, maxPlaneOnPath, bounce + 1,
                               ismMaxOrder, scatteredThisBounce, wallIdx, wallToPlane);
            rayOrigin = hitPoint + n * 1e-4f;
        }
    };

#ifdef _OPENMP
    #pragma omp parallel
    {
        std::vector<RayContribution> localContribs;
        bool cancelled = false;

        #pragma omp for schedule(dynamic, 64)
        for (int r = 0; r < numRays; ++r) {
            if (cancelled)
                continue;
            if ((r & 63) == 0 && isCancelled && isCancelled()) {
                cancelled = true;
                continue;
            }
            traceOneRay(r, localContribs);
        }

        #pragma omp critical
        contributions.insert(contributions.end(), localContribs.begin(), localContribs.end());
    }
#else
    for (int r = 0; r < numRays; ++r) {
        if ((r & 63) == 0 && isCancelled && isCancelled())
            break;
        traceOneRay(r, contributions);
    }
#endif

    if (isCancelled && isCancelled())
        return {};
    sortContributionsCanonically(contributions);
    return contributions;
}

std::pair<std::vector<RayContribution>, std::vector<RayContribution>> RayTracer::traceStereo(
    const Vec3f& sourcePos,
    const Vec3f& leftEarPos,
    const Vec3f& rightEarPos,
    const std::vector<Wall>& walls,
    const Bvh& bvh,
    int numRays,
    float listenerRadius,
    int maxBounces,
    float minEnergy,
    const Vec3f* headCenter,
    float headRadius,
    bool airAbsorption,
    const CancelCallback& isCancelled,
    int ismMaxOrder,
    const std::vector<int>* wallToPlane,
    int totalIsmPlanes,
    float temperatureC,
    float humidityPct)
{
    std::pair<std::vector<RayContribution>, std::vector<RayContribution>> result;
    if (numRays <= 0 || listenerRadius <= 0.0f)
        return result;

    const bool useBvh = !bvh.empty();
    const float soundSpeed = AirAbsorption::speedOfSound(temperatureC);
    const float maxDist = MAX_PROPAGATION_TIME_S * soundSpeed;
    const auto airCoeffs = AirAbsorption::materialBandCoeffs(temperatureC, humidityPct);
    const float rayEnergyScale = 4.0f / (static_cast<float>(numRays) * listenerRadius * listenerRadius);

    const Vec3f earVec = rightEarPos - leftEarPos;
    const float earVecLen = earVec.norm();
    const bool useCenteredBinaural = (headCenter != nullptr && headRadius > 0.0f && earVecLen > 1e-5f);
    const Vec3f rightAxis = (earVecLen > 1e-5f) ? Vec3f(earVec / earVecLen) : Vec3f(0.0f, -1.0f, 0.0f);

    std::array<float, NUM_FREQ_BANDS> initEnergy;
    initEnergy.fill(1.0f);

    const uint32_t traceSeed = seedForThisTrace();

    auto traceOneRay = [&](int rayIndex, std::vector<RayContribution>& outLeft,
                           std::vector<RayContribution>& outRight) {
        std::mt19937 rng = rayGenerator(traceSeed, rayIndex);
        Vec3f rayOrigin = sourcePos;
        Vec3f rayDir    = randomDirectionOnSphere(rng);
        auto energy     = initEnergy;
        float totalDist = 0.0f;
        bool pureSpecularValidPlanes = (ismMaxOrder >= 0);
        int prevPlaneId = -1;
        int maxPlaneOnPath = -1;

        for (int bounce = 0; bounce < maxBounces && totalDist < maxDist && !allBelowThreshold(energy, minEnergy); ++bounce) {
            int wallIdx = -1;
            float wallT = std::numeric_limits<float>::max();

            if (useBvh) {
                auto hit = bvh.closestHit(rayOrigin, rayDir);
                wallIdx = hit.wallIndex;
                wallT = hit.t;
            } else {
                for (int i = 0; i < static_cast<int>(walls.size()); ++i) {
                    auto t = RayPicking::rayTriangleIntersect(rayOrigin, rayDir, walls[i].triangle);
                    if (t && *t > 1e-4f && *t < wallT) {
                        wallT = *t;
                        wallIdx = i;
                    }
                }
            }

            const bool recordThisSegment = !isSegmentCoveredByIsm(
                bounce, ismMaxOrder, pureSpecularValidPlanes, maxPlaneOnPath, wallToPlane, totalIsmPlanes);
            if (recordThisSegment) {
                if (useCenteredBinaural) {
                    recordCenteredBinauralHit(rayOrigin, rayDir, wallT, totalDist, energy,
                                              *headCenter, rightAxis, listenerRadius, headRadius,
                                              rayEnergyScale, airAbsorption, airCoeffs, soundSpeed,
                                              outLeft, outRight);
                } else {
                    recordOmniOrSingleEarHit(rayOrigin, rayDir, wallT, totalDist, energy,
                                             leftEarPos, listenerRadius, rayEnergyScale,
                                             airAbsorption, airCoeffs, soundSpeed,
                                             headCenter, headRadius, outLeft);
                    recordOmniOrSingleEarHit(rayOrigin, rayDir, wallT, totalDist, energy,
                                             rightEarPos, listenerRadius, rayEnergyScale,
                                             airAbsorption, airCoeffs, soundSpeed,
                                             headCenter, headRadius, outRight);
                }
            }

            if (wallIdx < 0)
                break;

            totalDist += wallT;
            Vec3f hitPoint = rayOrigin + rayDir * wallT;
            for (int b = 0; b < NUM_FREQ_BANDS; ++b) {
                energy[b] *= std::max(0.0f, 1.0f - walls[wallIdx].absorption[b]);
                if (airAbsorption)
                    energy[b] *= std::exp(-airCoeffs[b] * wallT);
            }

            Vec3f n = unitNormalOf(walls[wallIdx]);
            if (rayDir.dot(n) > 0.0f) n = -n;
            bool scatteredThisBounce = false;
            rayDir = reflectDirection(rayDir, n, walls[wallIdx].scattering, scatteredThisBounce, rng);
            updateIsmPathState(pureSpecularValidPlanes, prevPlaneId, maxPlaneOnPath, bounce + 1,
                               ismMaxOrder, scatteredThisBounce, wallIdx, wallToPlane);
            rayOrigin = hitPoint + n * 1e-4f;
        }
    };

#ifdef _OPENMP
    #pragma omp parallel
    {
        std::vector<RayContribution> localLeft;
        std::vector<RayContribution> localRight;
        bool cancelled = false;

        #pragma omp for schedule(dynamic, 64)
        for (int r = 0; r < numRays; ++r) {
            if (cancelled)
                continue;
            if ((r & 63) == 0 && isCancelled && isCancelled()) {
                cancelled = true;
                continue;
            }
            traceOneRay(r, localLeft, localRight);
        }

        #pragma omp critical
        {
            result.first.insert(result.first.end(), localLeft.begin(), localLeft.end());
            result.second.insert(result.second.end(), localRight.begin(), localRight.end());
        }
    }
#else
    for (int r = 0; r < numRays; ++r) {
        if ((r & 63) == 0 && isCancelled && isCancelled())
            break;
        traceOneRay(r, result.first, result.second);
    }
#endif

    if (isCancelled && isCancelled())
        return {};
    sortContributionsCanonically(result.first);
    sortContributionsCanonically(result.second);
    return result;
}

uint32_t RayTracer::seedForThisTrace() const {
    return fixedSeed_ ? *fixedSeed_ : std::random_device{}();
}

std::mt19937 RayTracer::rayGenerator(uint32_t traceSeed, int rayIndex) {
    uint64_t z = (static_cast<uint64_t>(traceSeed) << 32) + static_cast<uint32_t>(rayIndex)
               + 0x9e3779b97f4a7c15ULL;
    z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ULL;
    z = (z ^ (z >> 27)) * 0x94d049bb133111ebULL;
    z = z ^ (z >> 31);
    return std::mt19937(static_cast<std::mt19937::result_type>(z ^ (z >> 32)));
}

Vec3f RayTracer::randomDirectionOnSphere(std::mt19937& rng) {
    std::uniform_real_distribution<float> dist(0.0f, 1.0f);

    float theta = 2.0f * static_cast<float>(M_PI) * dist(rng);
    float cosPhi = 1.0f - 2.0f * dist(rng);
    float sinPhi = std::sqrt(std::max(0.0f, 1.0f - cosPhi * cosPhi));

    return Vec3f(
        sinPhi * std::cos(theta),
        sinPhi * std::sin(theta),
        cosPhi
    );
}

Vec3f RayTracer::randomCosineHemisphere(const Vec3f& normal, std::mt19937& rng) {
    std::uniform_real_distribution<float> dist(0.0f, 1.0f);

    float u1 = dist(rng);
    float u2 = dist(rng);
    float r = std::sqrt(u1);
    float phi = 2.0f * static_cast<float>(M_PI) * u2;
    float x = r * std::cos(phi);
    float y = r * std::sin(phi);
    float z = std::sqrt(std::max(0.0f, 1.0f - u1));

    Vec3f up = (std::abs(normal.z()) < 0.99f) ? Vec3f(0.0f, 0.0f, 1.0f) : Vec3f(1.0f, 0.0f, 0.0f);
    Vec3f t1 = up.cross(normal).normalized();
    Vec3f t2 = normal.cross(t1);
    return (t1 * x + t2 * y + normal * z).normalized();
}

Vec3f RayTracer::reflectDirection(const Vec3f& dir, const Vec3f& normal,
                                  float scattering, bool& outScattered, std::mt19937& rng) {
    std::uniform_real_distribution<float> dist(0.0f, 1.0f);

    if (scattering > 1e-6f && dist(rng) < scattering) {
        outScattered = true;
        return randomCosineHemisphere(normal, rng);
    }

    outScattered = false;
    Vec3f specular = dir - 2.0f * dir.dot(normal) * normal;
    return specular.normalized();
}

} // namespace prs
