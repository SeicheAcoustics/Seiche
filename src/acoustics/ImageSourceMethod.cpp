#include "ImageSourceMethod.h"
#include "AirAbsorption.h"
#include "rendering/RayPicking.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <numeric>
#include <unordered_map>

#ifdef _OPENMP
#include <omp.h>
#endif

namespace prs {

namespace {

constexpr int MAX_SUPPORTED_ORDER = 12;
constexpr int EXACT_PLANE_THRESHOLD = 64;
constexpr int MAX_ISM_PLANES = 256;
constexpr float MIN_PLANE_AREA_FRACTION = 1e-4f;
// Strict coplanarity (<0.8 deg) so curved or faceted architectural walls keep distinct planes.
constexpr float COPLANAR_COS_TOL = 0.9999f;

inline float specularPressureFactor(float absorption, float scattering) {
    float reflEnergy = std::max(0.0f, 1.0f - absorption) * std::max(0.0f, 1.0f - scattering);
    return std::sqrt(reflEnergy);
}

inline bool allBelowThreshold(const std::array<float, NUM_FREQ_BANDS>& att, float threshold) {
    for (float a : att)
        if (a > threshold) return false;
    return true;
}

inline bool aabbInHalfSpace(const AABB& box, const Vec3f& nOut, float dOut, float tol) {
    float maxProj = (nOut.x() >= 0.0f ? nOut.x() * box.max.x() : nOut.x() * box.min.x())
                  + (nOut.y() >= 0.0f ? nOut.y() * box.max.y() : nOut.y() * box.min.y())
                  + (nOut.z() >= 0.0f ? nOut.z() * box.max.z() : nOut.z() * box.min.z());
    return maxProj >= dOut - tol;
}

inline bool pointInExpandedAABB(const Vec3f& p, const AABB& box, float pad) {
    return p.x() >= box.min.x() - pad && p.x() <= box.max.x() + pad &&
           p.y() >= box.min.y() - pad && p.y() <= box.max.y() + pad &&
           p.z() >= box.min.z() - pad && p.z() <= box.max.z() + pad;
}

inline bool coneIntersectsSphere(const Vec3f& apex, const Vec3f& axis, float theta,
                                 const Vec3f& center, float radius) {
    if (theta >= static_cast<float>(M_PI) - 1e-4f)
        return true;
    Vec3f v = center - apex;
    float d2 = v.squaredNorm();
    float rPad = radius + 1e-4f;
    if (d2 <= rPad * rPad)
        return true;
    float d = std::sqrt(d2);
    float alpha = std::asin(std::min(1.0f, rPad / d));
    float sum = theta + alpha + 1e-3f;
    if (sum >= static_cast<float>(M_PI))
        return true;
    return v.dot(axis) >= d * std::cos(sum);
}

inline bool pointInCone(const Vec3f& apex, const Vec3f& axis, float cosTheta, float theta,
                        const Vec3f& pt) {
    if (theta >= static_cast<float>(M_PI) - 1e-4f)
        return true;
    Vec3f v = pt - apex;
    float d = v.norm();
    if (d <= 1e-6f)
        return true;
    return v.dot(axis) >= d * cosTheta;
}

// Computes a 100%-conservative bounding spherical cap for C(a1, th1) intersect C(a2, th2).
// Returns false only when the two caps are provably disjoint.
inline bool intersectSphericalCaps(const Vec3f& a1, float th1,
                                   const Vec3f& a2, float th2,
                                   Vec3f& outAxis, float& outTheta) {
    constexpr float kPi = static_cast<float>(M_PI);
    constexpr float kHalfPi = 0.5f * kPi;

    if (th1 >= kPi - 1e-4f) {
        outAxis = a2;
        outTheta = th2;
        return true;
    }
    if (th2 >= kPi - 1e-4f) {
        outAxis = a1;
        outTheta = th1;
        return true;
    }

    float cd = std::clamp(a1.dot(a2), -1.0f, 1.0f);
    float delta = std::acos(cd);
    if (delta > th1 + th2 + 2e-3f)
        return false;

    if (delta + th1 <= th2) {
        outAxis = a1;
        outTheta = th1;
        return true;
    }
    if (delta + th2 <= th1) {
        outAxis = a2;
        outTheta = th2;
        return true;
    }

    if (th1 >= kHalfPi - 1e-3f || th2 >= kHalfPi - 1e-3f || delta < 1e-4f) {
        if (th1 <= th2) {
            outAxis = a1;
            outTheta = th1;
        } else {
            outAxis = a2;
            outTheta = th2;
        }
        return true;
    }

    float cos1 = std::cos(th1);
    float cos2 = std::cos(th2);
    float sinDelta = std::sin(delta);
    float tanX = (cos2 / cos1 - cd) / sinDelta;
    float x = std::atan(tanX);

    if (x <= 0.0f) {
        outAxis = a1;
        outTheta = th1;
        return true;
    }
    if (x >= delta) {
        outAxis = a2;
        outTheta = th2;
        return true;
    }

    float cosR = std::clamp(cos1 / std::cos(x), -1.0f, 1.0f);
    float rNew = std::acos(cosR) + 2e-3f;
    if (rNew >= std::min(th1, th2)) {
        if (th1 <= th2) {
            outAxis = a1;
            outTheta = th1;
        } else {
            outAxis = a2;
            outTheta = th2;
        }
        return true;
    }

    float w1 = std::sin(delta - x) / sinDelta;
    float w2 = std::sin(x) / sinDelta;
    Vec3f ax = w1 * a1 + w2 * a2;
    float axLen = ax.norm();
    if (axLen < 1e-8f) {
        outAxis = a1;
        outTheta = th1;
        return true;
    }
    outAxis = ax / axLen;
    outTheta = rNew;
    return true;
}

struct ReflectorPlane {
    Vec3f normal = Vec3f::Zero();
    float d = 0.0f;
    float area = 0.0f;
    AABB bounds;
    Vec3f sphereCenter = Vec3f::Zero();
    float sphereRadius = 0.0f;
    std::array<float, NUM_FREQ_BANDS> maxReflectivity{};

    Vec3f reflectPoint(const Vec3f& pt) const {
        float dist = normal.dot(pt) - d;
        return pt - 2.0f * dist * normal;
    }
};

struct SpatialBvhNode {
    AABB bounds;
    Vec3f sphereCenter = Vec3f::Zero();
    float sphereRadius = 0.0f;
    int left = -1;
    int right = -1;
    int first = 0;
    int count = 0;

    bool isLeaf() const { return count > 0; }
};

struct ListenerImage {
    int planeId = -1;
    Vec3f position = Vec3f::Zero();
    Vec3f nSide = Vec3f::Zero(); // oriented toward listener: nSide.dot(L) - dSide > 0
    float dSide = 0.0f;
};

struct NormalGridHash {
    size_t operator()(uint64_t k) const noexcept {
        k ^= k >> 33;
        k *= 0xff51afd7ed558ccdULL;
        k ^= k >> 33;
        return static_cast<size_t>(k);
    }
};

uint64_t packNormalCell(int gx, int gy, int gz) {
    uint64_t ux = static_cast<uint64_t>(static_cast<uint32_t>(gx + 1024)) & 0xFFFFFULL;
    uint64_t uy = static_cast<uint64_t>(static_cast<uint32_t>(gy + 1024)) & 0xFFFFFULL;
    uint64_t uz = static_cast<uint64_t>(static_cast<uint32_t>(gz + 1024)) & 0xFFFFFULL;
    return (ux << 40) | (uy << 20) | uz;
}

} // namespace

struct ImageSourceMethod::PlaneScene {
    std::vector<ReflectorPlane> planes;
    std::vector<int> wallToPlane;
    std::vector<SpatialBvhNode> planeBvh;
    std::vector<int> planeBvhOrder;
    float planeTol = 1e-3f;

    void buildPlaneBvh() {
        planeBvh.clear();
        int m = static_cast<int>(planes.size());
        if (m == 0) return;

        planeBvhOrder.resize(m);
        std::iota(planeBvhOrder.begin(), planeBvhOrder.end(), 0);
        planeBvh.reserve(2 * m);
        planeBvh.push_back(SpatialBvhNode{});
        buildPlaneBvhRecursive(0, 0, m);
    }

    void buildPlaneBvhRecursive(int nodeIdx, int start, int end) {
        AABB box;
        AABB centroidBox;
        for (int i = start; i < end; ++i) {
            const auto& pl = planes[planeBvhOrder[i]];
            box.expand(pl.bounds);
            centroidBox.expand(pl.sphereCenter);
        }

        Vec3f sc = (box.min + box.max) * 0.5f;
        float sr = 0.5f * (box.max - box.min).norm();

        planeBvh[nodeIdx].bounds = box;
        planeBvh[nodeIdx].sphereCenter = sc;
        planeBvh[nodeIdx].sphereRadius = sr;

        int count = end - start;
        if (count <= 6) {
            planeBvh[nodeIdx].first = start;
            planeBvh[nodeIdx].count = count;
            return;
        }

        int axis = centroidBox.longestAxis();
        int mid = start + count / 2;
        std::nth_element(planeBvhOrder.begin() + start,
                         planeBvhOrder.begin() + mid,
                         planeBvhOrder.begin() + end,
                         [&](int a, int b) {
                             return planes[a].sphereCenter[axis] < planes[b].sphereCenter[axis];
                         });

        int leftIdx = static_cast<int>(planeBvh.size());
        planeBvh.push_back(SpatialBvhNode{});
        int rightIdx = static_cast<int>(planeBvh.size());
        planeBvh.push_back(SpatialBvhNode{});

        planeBvh[nodeIdx].left = leftIdx;
        planeBvh[nodeIdx].right = rightIdx;

        buildPlaneBvhRecursive(leftIdx, start, mid);
        buildPlaneBvhRecursive(rightIdx, mid, end);
    }
};

ImageSourceMethod::ImageSourceMethod() = default;
ImageSourceMethod::~ImageSourceMethod() = default;

int ImageSourceMethod::activePlaneLimitForOrder(int order, int totalPlanes) {
    if (totalPlanes <= 16)
        return totalPlanes;
    if (order <= 1)
        return std::min(totalPlanes, MAX_ISM_PLANES);
    if (order == 2)
        return std::min(totalPlanes, 64);
    if (order == 3)
        return std::min(totalPlanes, 28);
    if (order == 4)
        return std::min(totalPlanes, 18);
    if (order == 5)
        return std::min(totalPlanes, 12);
    return std::min(totalPlanes, 10);
}

void ImageSourceMethod::getPlaneMapping(const std::vector<Wall>& walls,
                                        std::vector<int>& outWallToPlane,
                                        int& outTotalPlanes) {
    const PlaneScene& scene = getOrBuildScene(walls);
    outWallToPlane = scene.wallToPlane;
    outTotalPlanes = static_cast<int>(scene.planes.size());
}

const ImageSourceMethod::PlaneScene& ImageSourceMethod::getOrBuildScene(const std::vector<Wall>& walls) {
    if (cachedScene_ && cachedWallsPtr_ == walls.data() && cachedWallsCount_ == walls.size())
        return *cachedScene_;

    auto scene = std::make_shared<PlaneScene>();
    const int nWalls = static_cast<int>(walls.size());
    scene->wallToPlane.assign(nWalls, -1);

    if (nWalls == 0) {
        cachedScene_ = scene;
        cachedWallsPtr_ = walls.data();
        cachedWallsCount_ = walls.size();
        return *cachedScene_;
    }

    AABB sceneBounds;
    for (const auto& w : walls) {
        sceneBounds.expand(w.triangle.v0);
        sceneBounds.expand(w.triangle.v1);
        sceneBounds.expand(w.triangle.v2);
    }
    float sceneDiag = sceneBounds.extent().norm();
    float distTol = std::max(1e-4f, sceneDiag * 1e-4f);
    scene->planeTol = std::max(1e-3f, 2.5f * distTol);

    struct RawCluster {
        Vec3f refNormal = Vec3f::Zero();
        float refD = 0.0f;
        Vec3f normalSum = Vec3f::Zero();
        Vec3f centroidSum = Vec3f::Zero();
        float totalArea = 0.0f;
        AABB bounds;
        std::array<float, NUM_FREQ_BANDS> maxRefl{};
        std::vector<int> wallIndices;
    };

    std::vector<RawCluster> clusters;
    std::unordered_map<uint64_t, std::vector<int>, NormalGridHash> grid;
    constexpr float kNormalGridScale = 32.0f;
    float totalRoomArea = 0.0f;

    auto triVerticesOnPlane = [&](const Triangle& tri, const Vec3f& nRef, float dRef) -> bool {
        return std::abs(nRef.dot(tri.v0) - dRef) <= distTol &&
               std::abs(nRef.dot(tri.v1) - dRef) <= distTol &&
               std::abs(nRef.dot(tri.v2) - dRef) <= distTol;
    };

    for (int wi = 0; wi < nWalls; ++wi) {
        const auto& tri = walls[wi].triangle;
        Vec3f e1 = tri.v1 - tri.v0;
        Vec3f e2 = tri.v2 - tri.v0;
        Vec3f cross = e1.cross(e2);
        float crossNorm = cross.norm();
        float area = 0.5f * crossNorm;
        if (area < 1e-8f)
            continue;

        totalRoomArea += area;
        Vec3f n = cross / crossNorm;
        // Canonical hemisphere so opposite-winding coplanar triangles share one plane
        if (n.x() < -1e-5f ||
            (std::abs(n.x()) <= 1e-5f && n.y() < -1e-5f) ||
            (std::abs(n.x()) <= 1e-5f && std::abs(n.y()) <= 1e-5f && n.z() < 0.0f)) {
            n = -n;
        }
        float d = n.dot(tri.v0);
        Vec3f centroid = (tri.v0 + tri.v1 + tri.v2) / 3.0f;

        int gx = static_cast<int>(std::floor(n.x() * kNormalGridScale));
        int gy = static_cast<int>(std::floor(n.y() * kNormalGridScale));
        int gz = static_cast<int>(std::floor(n.z() * kNormalGridScale));

        int matchedCluster = -1;
        float matchedSign = 1.0f;

        for (int dx = -1; dx <= 1 && matchedCluster < 0; ++dx) {
            for (int dy = -1; dy <= 1 && matchedCluster < 0; ++dy) {
                for (int dz = -1; dz <= 1 && matchedCluster < 0; ++dz) {
                    auto it = grid.find(packNormalCell(gx + dx, gy + dy, gz + dz));
                    if (it == grid.end()) continue;
                    for (int cid : it->second) {
                        const auto& cl = clusters[cid];
                        float dot = n.dot(cl.refNormal);
                        if (dot >= COPLANAR_COS_TOL && triVerticesOnPlane(tri, cl.refNormal, cl.refD)) {
                            matchedCluster = cid;
                            matchedSign = 1.0f;
                            break;
                        }
                        if (dot <= -COPLANAR_COS_TOL && triVerticesOnPlane(tri, -cl.refNormal, -cl.refD)) {
                            matchedCluster = cid;
                            matchedSign = -1.0f;
                            break;
                        }
                    }
                }
            }
        }

        if (matchedCluster >= 0) {
            auto& cl = clusters[matchedCluster];
            cl.normalSum += (matchedSign * n) * area;
            cl.centroidSum += centroid * area;
            cl.totalArea += area;
            cl.bounds.expand(tri.v0);
            cl.bounds.expand(tri.v1);
            cl.bounds.expand(tri.v2);
            for (int b = 0; b < NUM_FREQ_BANDS; ++b)
                cl.maxRefl[b] = std::max(cl.maxRefl[b],
                                         specularPressureFactor(walls[wi].absorption[b], walls[wi].scattering));
            cl.wallIndices.push_back(wi);
        } else {
            int cid = static_cast<int>(clusters.size());
            RawCluster cl;
            cl.refNormal = n;
            cl.refD = d;
            cl.normalSum = n * area;
            cl.centroidSum = centroid * area;
            cl.totalArea = area;
            cl.bounds.expand(tri.v0);
            cl.bounds.expand(tri.v1);
            cl.bounds.expand(tri.v2);
            for (int b = 0; b < NUM_FREQ_BANDS; ++b)
                cl.maxRefl[b] = specularPressureFactor(walls[wi].absorption[b], walls[wi].scattering);
            cl.wallIndices.push_back(wi);
            clusters.push_back(std::move(cl));
            grid[packNormalCell(gx, gy, gz)].push_back(cid);
        }
    }

    // Select active ISM reflector planes.
    // Small/medium rooms keep every plane; dense architectural meshes drop sub-wavelength
    // micro-facets from infinite-plane expansion (their specular reflections are seamlessly
    // handled by Monte Carlo ray tracing via wallToPlane[wi] == -1).
    std::vector<int> selectedClusterIds;
    selectedClusterIds.reserve(clusters.size());
    const bool filterMicroFacets = static_cast<int>(clusters.size()) > EXACT_PLANE_THRESHOLD;
    const float minPlaneArea = filterMicroFacets ? (totalRoomArea * MIN_PLANE_AREA_FRACTION) : 0.0f;

    for (int cid = 0; cid < static_cast<int>(clusters.size()); ++cid) {
        if (clusters[cid].totalArea < minPlaneArea)
            continue;
        if (clusters[cid].normalSum.squaredNorm() < 1e-16f)
            continue;
        selectedClusterIds.push_back(cid);
    }

    if (static_cast<int>(selectedClusterIds.size()) > MAX_ISM_PLANES) {
        std::partial_sort(selectedClusterIds.begin(),
                          selectedClusterIds.begin() + MAX_ISM_PLANES,
                          selectedClusterIds.end(),
                          [&](int a, int b) {
                              return clusters[a].totalArea > clusters[b].totalArea;
                          });
        selectedClusterIds.resize(MAX_ISM_PLANES);
    } else {
        std::sort(selectedClusterIds.begin(),
                  selectedClusterIds.end(),
                  [&](int a, int b) {
                      return clusters[a].totalArea > clusters[b].totalArea;
                  });
    }

    scene->planes.reserve(selectedClusterIds.size());
    for (int cid : selectedClusterIds) {
        const auto& cl = clusters[cid];
        ReflectorPlane pl;
        pl.normal = cl.normalSum.normalized();
        Vec3f meanCentroid = cl.centroidSum / cl.totalArea;
        pl.d = pl.normal.dot(meanCentroid);
        pl.area = cl.totalArea;
        pl.bounds = cl.bounds;
        pl.maxReflectivity = cl.maxRefl;

        Vec3f boxMid = (cl.bounds.min + cl.bounds.max) * 0.5f;
        pl.sphereCenter = boxMid - (pl.normal.dot(boxMid) - pl.d) * pl.normal;

        float maxR2 = 0.0f;
        int activePid = static_cast<int>(scene->planes.size());
        for (int wi : cl.wallIndices) {
            scene->wallToPlane[wi] = activePid;
            const auto& tri = walls[wi].triangle;
            maxR2 = std::max(maxR2, (tri.v0 - pl.sphereCenter).squaredNorm());
            maxR2 = std::max(maxR2, (tri.v1 - pl.sphereCenter).squaredNorm());
            maxR2 = std::max(maxR2, (tri.v2 - pl.sphereCenter).squaredNorm());
        }
        pl.sphereRadius = std::sqrt(maxR2);
        scene->planes.push_back(pl);
    }

    scene->buildPlaneBvh();

    cachedScene_ = scene;
    cachedWallsPtr_ = walls.data();
    cachedWallsCount_ = walls.size();
    return *cachedScene_;
}

std::vector<ImageSource> ImageSourceMethod::compute(
    const Vec3f& sourcePos,
    const Vec3f& listenerPos,
    const std::vector<Wall>& walls,
    int maxOrder,
    const CancelCallback& isCancelled,
    bool airAbsorption,
    float temperatureC,
    float humidityPct)
{
    Bvh localBvh;
    localBvh.build(walls);
    return compute(sourcePos, listenerPos, walls, localBvh, maxOrder, isCancelled,
                   airAbsorption, temperatureC, humidityPct);
}

std::vector<ImageSource> ImageSourceMethod::compute(
    const Vec3f& sourcePos,
    const Vec3f& listenerPos,
    const std::vector<AcousticSurface>& surfaces,
    const Bvh& bvh,
    int maxOrder,
    const CancelCallback& isCancelled,
    bool airAbsorption,
    float temperatureC,
    float humidityPct)
{
    if (!bvh.empty() && bvh.walls() != nullptr) {
        return compute(sourcePos, listenerPos, *bvh.walls(), bvh, maxOrder, isCancelled,
                       airAbsorption, temperatureC, humidityPct);
    }

    const float c = AirAbsorption::speedOfSound(temperatureC);
    const auto airCoeffs = AirAbsorption::materialBandCoeffs(temperatureC, humidityPct);

    std::vector<ImageSource> results;
    if (surfaces.empty() && bvh.empty()) {
        float dist = (listenerPos - sourcePos).norm();
        ImageSource direct;
        direct.position = sourcePos;
        direct.distance = dist;
        float invDist = 1.0f / std::max(dist, 0.001f);
        for (int b = 0; b < NUM_FREQ_BANDS; ++b) {
            float air = airAbsorption ? std::exp(-0.5f * airCoeffs[b] * dist) : 1.0f;
            direct.attenuation[b] = invDist * air;
        }
        direct.delay = dist / c;
        direct.order = 0;
        results.push_back(direct);
    }
    return results;
}

std::vector<ImageSource> ImageSourceMethod::compute(
    const Vec3f& sourcePos,
    const Vec3f& listenerPos,
    const std::vector<Wall>& walls,
    const Bvh& bvh,
    int maxOrder,
    const CancelCallback& isCancelled,
    bool airAbsorption,
    float temperatureC,
    float humidityPct)
{
    std::vector<ImageSource> valid;
    maxOrder = std::clamp(maxOrder, 0, MAX_SUPPORTED_ORDER);

    if (isCancelled && isCancelled())
        return valid;

    const float c = AirAbsorption::speedOfSound(temperatureC);
    const auto airCoeffs = AirAbsorption::materialBandCoeffs(temperatureC, humidityPct);

    // Direct sound (order 0)
    {
        Vec3f toListener = listenerPos - sourcePos;
        float dist = toListener.norm();
        bool visible = true;
        if (dist > 2e-4f && !bvh.empty()) {
            visible = !bvh.anyHit(sourcePos, toListener / dist, 1e-4f, dist - 1e-4f);
        }
        if (visible) {
            ImageSource direct;
            direct.position = sourcePos;
            direct.distance = dist;
            float invDist = 1.0f / std::max(dist, 0.001f);
            for (int b = 0; b < NUM_FREQ_BANDS; ++b) {
                float air = airAbsorption ? std::exp(-0.5f * airCoeffs[b] * dist) : 1.0f;
                direct.attenuation[b] = invDist * air;
            }
            direct.delay = dist / c;
            direct.order = 0;
            valid.push_back(direct);
        }
    }

    if (maxOrder <= 0 || walls.empty() || bvh.empty())
        return valid;

    const PlaneScene& scene = getOrBuildScene(walls);
    const int totalPlanes = static_cast<int>(scene.planes.size());
    if (totalPlanes == 0)
        return valid;

    const int order1Limit = activePlaneLimitForOrder(1, totalPlanes);
    const int order2Limit = activePlaneLimitForOrder(2, totalPlanes);

    // Exact Borish (1984) back-tracing validation for candidate plane path [0..order-1]
    auto validatePath = [&](int order,
                            const int* pathPlanes,
                            const Vec3f* imageChain,
                            ImageSource& outSource) -> bool {
        Vec3f curr = listenerPos;
        std::array<float, NUM_FREQ_BANDS> att;
        att.fill(1.0f);
        int hitWalls[MAX_SUPPORTED_ORDER];

        for (int m = order; m >= 1; --m) {
            int pid = pathPlanes[m - 1];
            const ReflectorPlane& pl = scene.planes[pid];
            const Vec3f& img = imageChain[m];

            float sCurr = pl.normal.dot(curr) - pl.d;
            float sImg  = pl.normal.dot(img)  - pl.d;
            if (sCurr * sImg >= -1e-9f)
                return false;

            Vec3f seg = img - curr;
            float segLen = seg.norm();
            if (segLen <= 2e-4f)
                return false;
            Vec3f dir = seg / segLen;

            float denom = pl.normal.dot(dir);
            if (std::abs(denom) <= 1e-7f)
                return false;
            float tPlane = -sCurr / denom;
            if (tPlane <= 1e-4f || tPlane >= segLen - 1e-4f)
                return false;

            Vec3f rApprox = curr + dir * tPlane;
            if (!pointInExpandedAABB(rApprox, pl.bounds, scene.planeTol))
                return false;

            BvhHit hit = bvh.closestHit(curr, dir, 1e-4f);
            if (hit.wallIndex < 0 || hit.t >= segLen - 1e-4f)
                return false;
            if (scene.wallToPlane[hit.wallIndex] != pid)
                return false;

            const Wall& hitWall = walls[hit.wallIndex];
            for (int b = 0; b < NUM_FREQ_BANDS; ++b)
                att[b] *= specularPressureFactor(hitWall.absorption[b], hitWall.scattering);
            if (allBelowThreshold(att, 1e-6f))
                return false;

            hitWalls[m - 1] = hit.wallIndex;
            curr = curr + dir * hit.t;
        }

        // Final line-of-sight segment from first bounce R_1 back to source S
        Vec3f toSource = sourcePos - curr;
        float distToSource = toSource.norm();
        if (distToSource > 2e-4f) {
            if (bvh.anyHit(curr, toSource / distToSource, 1e-4f, distToSource - 1e-4f))
                return false;
        }

        float totalDist = (listenerPos - imageChain[order]).norm();
        float invDist = 1.0f / std::max(totalDist, 0.001f);
        outSource.position = imageChain[order];
        outSource.distance = totalDist;
        for (int b = 0; b < NUM_FREQ_BANDS; ++b) {
            float air = airAbsorption ? std::exp(-0.5f * airCoeffs[b] * totalDist) : 1.0f;
            outSource.attenuation[b] = att[b] * invDist * air;
        }
        outSource.delay = totalDist / c;
        outSource.order = order;
        outSource.wallPath.assign(hitWalls, hitWalls + order);
        return true;
    };

    // Build 1-step image listeners L'_q and a point BVH over them for fast final-bounce queries
    std::vector<ListenerImage> listenerImages;
    std::vector<SpatialBvhNode> listenerBvh;
    std::vector<int> listenerBvhOrder;

    if (maxOrder >= 2) {
        listenerImages.reserve(order2Limit);
        for (int q = 0; q < order2Limit; ++q) {
            const auto& pl = scene.planes[q];
            float h = pl.normal.dot(listenerPos) - pl.d;
            if (std::abs(h) <= 1e-5f)
                continue;
            ListenerImage li;
            li.planeId = q;
            li.position = listenerPos - 2.0f * h * pl.normal;
            if (h > 0.0f) {
                li.nSide = pl.normal;
                li.dSide = pl.d;
            } else {
                li.nSide = -pl.normal;
                li.dSide = -pl.d;
            }
            listenerImages.push_back(li);
        }

        int nLi = static_cast<int>(listenerImages.size());
        if (nLi > 0) {
            listenerBvhOrder.resize(nLi);
            std::iota(listenerBvhOrder.begin(), listenerBvhOrder.end(), 0);
            listenerBvh.reserve(2 * nLi);
            listenerBvh.push_back(SpatialBvhNode{});

            auto buildLiBvh = [&](auto& self, int nodeIdx, int start, int end) -> void {
                AABB box;
                for (int i = start; i < end; ++i)
                    box.expand(listenerImages[listenerBvhOrder[i]].position);
                Vec3f sc = (box.min + box.max) * 0.5f;
                float sr = 0.5f * (box.max - box.min).norm();
                listenerBvh[nodeIdx].bounds = box;
                listenerBvh[nodeIdx].sphereCenter = sc;
                listenerBvh[nodeIdx].sphereRadius = sr;

                int count = end - start;
                if (count <= 8) {
                    listenerBvh[nodeIdx].first = start;
                    listenerBvh[nodeIdx].count = count;
                    return;
                }
                int axis = box.longestAxis();
                int mid = start + count / 2;
                std::nth_element(listenerBvhOrder.begin() + start,
                                 listenerBvhOrder.begin() + mid,
                                 listenerBvhOrder.begin() + end,
                                 [&](int a, int b) {
                                     return listenerImages[a].position[axis] < listenerImages[b].position[axis];
                                 });
                int leftIdx = static_cast<int>(listenerBvh.size());
                listenerBvh.push_back(SpatialBvhNode{});
                int rightIdx = static_cast<int>(listenerBvh.size());
                listenerBvh.push_back(SpatialBvhNode{});
                listenerBvh[nodeIdx].left = leftIdx;
                listenerBvh[nodeIdx].right = rightIdx;
                self(self, leftIdx, start, mid);
                self(self, rightIdx, mid, end);
            };
            buildLiBvh(buildLiBvh, 0, 0, nLi);
        }
    }

    auto processTopBranch = [&](int p1, std::vector<ImageSource>& outVec) {
        if (isCancelled && isCancelled())
            return;

        const ReflectorPlane& pl1 = scene.planes[p1];
        float h1 = pl1.normal.dot(sourcePos) - pl1.d;
        if (std::abs(h1) <= 1e-5f)
            return;

        std::array<float, NUM_FREQ_BANDS> maxAtt1 = pl1.maxReflectivity;
        if (allBelowThreshold(maxAtt1, 1e-6f))
            return;

        int pathPlanes[MAX_SUPPORTED_ORDER];
        Vec3f imageChain[MAX_SUPPORTED_ORDER + 1];
        imageChain[0] = sourcePos;
        pathPlanes[0] = p1;
        imageChain[1] = sourcePos - 2.0f * h1 * pl1.normal;

        Vec3f nOut1 = (h1 > 0.0f) ? pl1.normal : -pl1.normal;
        float dOut1 = (h1 > 0.0f) ? pl1.d      : -pl1.d;

        Vec3f vc1 = pl1.sphereCenter - imageChain[1];
        float dc1 = vc1.norm();
        Vec3f axis1;
        float theta1;
        if (dc1 > pl1.sphereRadius + 1e-5f) {
            axis1 = vc1 / dc1;
            theta1 = std::min(static_cast<float>(M_PI),
                              std::asin(std::min(1.0f, pl1.sphereRadius / dc1)) + 1e-3f);
        } else if (std::abs(h1) > scene.planeTol) {
            axis1 = nOut1;
            theta1 = 0.5f * static_cast<float>(M_PI) + 2e-3f;
        } else {
            axis1 = Vec3f(1.0f, 0.0f, 0.0f);
            theta1 = static_cast<float>(M_PI);
        }

        auto checkDirectToListener = [&](int order, const Vec3f& nOut, float dOut,
                                         const Vec3f& coneAxis, float coneTheta) {
            if (nOut.dot(listenerPos) < dOut - scene.planeTol)
                return;
            float cosTh = (coneTheta < static_cast<float>(M_PI) - 1e-4f) ? std::cos(coneTheta) : -2.0f;
            if (!pointInCone(imageChain[order], coneAxis, cosTh, coneTheta, listenerPos))
                return;
            ImageSource is;
            if (validatePath(order, pathPlanes, imageChain, is))
                outVec.push_back(std::move(is));
        };

        auto queryFinalBounce = [&](int order, int prevPid, const Vec3f& nOut, float dOut,
                                    const Vec3f& coneAxis, float coneTheta,
                                    const std::array<float, NUM_FREQ_BANDS>& maxAtt) {
            if (listenerBvh.empty())
                return;

            const int finalOrderLimit = activePlaneLimitForOrder(order + 1, totalPlanes);
            const Vec3f& img = imageChain[order];
            const AABB& prevBounds = scene.planes[prevPid].bounds;
            float cosTh = (coneTheta < static_cast<float>(M_PI) - 1e-4f) ? std::cos(coneTheta) : -2.0f;

            int stack[64];
            int sp = 0;
            stack[sp++] = 0;

            while (sp > 0) {
                int nid = stack[--sp];
                const SpatialBvhNode& node = listenerBvh[nid];

                if (!aabbInHalfSpace(node.bounds, nOut, dOut, scene.planeTol))
                    continue;
                if (!coneIntersectsSphere(img, coneAxis, coneTheta, node.sphereCenter, node.sphereRadius))
                    continue;

                if (node.isLeaf()) {
                    for (int i = 0; i < node.count; ++i) {
                        const ListenerImage& li = listenerImages[listenerBvhOrder[node.first + i]];
                        int q = li.planeId;
                        if (q == prevPid || q >= finalOrderLimit)
                            continue;
                        if (nOut.dot(li.position) < dOut - scene.planeTol)
                            continue;
                        // img must be on the listener side of plane q so [img, L'_q] crosses plane q
                        if (li.nSide.dot(img) < li.dSide - scene.planeTol)
                            continue;
                        if (!pointInCone(img, coneAxis, cosTh, coneTheta, li.position))
                            continue;

                        std::array<float, NUM_FREQ_BANDS> nextAtt;
                        const auto& qRefl = scene.planes[q].maxReflectivity;
                        for (int b = 0; b < NUM_FREQ_BANDS; ++b)
                            nextAtt[b] = maxAtt[b] * qRefl[b];
                        if (allBelowThreshold(nextAtt, 1e-6f))
                            continue;

                        // Fast dual-AABB segment intersection test before touching the triangle BVH
                        Vec3f seg = li.position - img;
                        float denPrev = nOut.dot(seg);
                        if (denPrev <= 1e-7f)
                            continue;
                        float t1 = (dOut - nOut.dot(img)) / denPrev;
                        if (t1 <= 0.0f || t1 >= 1.0f)
                            continue;
                        if (!pointInExpandedAABB(img + seg * t1, prevBounds, scene.planeTol))
                            continue;

                        float denQ = li.nSide.dot(seg);
                        if (denQ >= -1e-7f)
                            continue;
                        float t2 = (li.dSide - li.nSide.dot(img)) / denQ;
                        if (t2 <= t1 - 1e-4f || t2 >= 1.0f)
                            continue;
                        if (!pointInExpandedAABB(img + seg * t2, scene.planes[q].bounds, scene.planeTol))
                            continue;

                        pathPlanes[order] = q;
                        imageChain[order + 1] = scene.planes[q].reflectPoint(img);

                        ImageSource is;
                        if (validatePath(order + 1, pathPlanes, imageChain, is))
                            outVec.push_back(std::move(is));
                    }
                } else {
                    stack[sp++] = node.left;
                    stack[sp++] = node.right;
                }
            }
        };

        auto dfs = [&](auto& self, int order, int prevPid, int maxPlaneOnPath,
                       const Vec3f& nOut, float dOut,
                       const Vec3f& coneAxis, float coneTheta,
                       const std::array<float, NUM_FREQ_BANDS>& maxAtt) -> void {
            if (isCancelled && isCancelled())
                return;

            checkDirectToListener(order, nOut, dOut, coneAxis, coneTheta);

            if (order >= maxOrder)
                return;

            const int nextOrderLimit = activePlaneLimitForOrder(order + 1, totalPlanes);
            if (maxPlaneOnPath >= nextOrderLimit)
                return;

            if (order == maxOrder - 1) {
                queryFinalBounce(order, prevPid, nOut, dOut, coneAxis, coneTheta, maxAtt);
                return;
            }

            if (scene.planeBvh.empty())
                return;

            const Vec3f& img = imageChain[order];
            std::vector<int> candidates;
            candidates.reserve(32);

            int stack[64];
            int sp = 0;
            stack[sp++] = 0;
            while (sp > 0) {
                int nid = stack[--sp];
                const SpatialBvhNode& node = scene.planeBvh[nid];

                if (!aabbInHalfSpace(node.bounds, nOut, dOut, scene.planeTol))
                    continue;
                if (!coneIntersectsSphere(img, coneAxis, coneTheta, node.sphereCenter, node.sphereRadius))
                    continue;

                if (node.isLeaf()) {
                    for (int i = 0; i < node.count; ++i) {
                        int pid = scene.planeBvhOrder[node.first + i];
                        if (pid == prevPid || pid >= nextOrderLimit)
                            continue;
                        const ReflectorPlane& pl = scene.planes[pid];
                        if (!aabbInHalfSpace(pl.bounds, nOut, dOut, scene.planeTol))
                            continue;
                        if (!coneIntersectsSphere(img, coneAxis, coneTheta, pl.sphereCenter, pl.sphereRadius))
                            continue;
                        candidates.push_back(pid);
                    }
                } else {
                    stack[sp++] = node.left;
                    stack[sp++] = node.right;
                }
            }

            for (int pid : candidates) {
                const ReflectorPlane& pl = scene.planes[pid];
                float h = pl.normal.dot(img) - pl.d;
                if (std::abs(h) <= 1e-5f)
                    continue;

                std::array<float, NUM_FREQ_BANDS> nextAtt;
                for (int b = 0; b < NUM_FREQ_BANDS; ++b)
                    nextAtt[b] = maxAtt[b] * pl.maxReflectivity[b];
                if (allBelowThreshold(nextAtt, 1e-6f))
                    continue;

                Vec3f nextImg = img - 2.0f * h * pl.normal;
                Vec3f nextNOut = (h > 0.0f) ? pl.normal : -pl.normal;
                float nextDOut = (h > 0.0f) ? pl.d      : -pl.d;

                Vec3f reflAxis = (coneTheta < static_cast<float>(M_PI) - 1e-4f)
                    ? (coneAxis - 2.0f * coneAxis.dot(pl.normal) * pl.normal)
                    : Vec3f(1.0f, 0.0f, 0.0f);

                Vec3f vc = pl.sphereCenter - nextImg;
                float dc = vc.norm();
                Vec3f apAxis;
                float apTheta;
                if (dc > pl.sphereRadius + 1e-5f) {
                    apAxis = vc / dc;
                    apTheta = std::min(static_cast<float>(M_PI),
                                       std::asin(std::min(1.0f, pl.sphereRadius / dc)) + 1e-3f);
                } else if (std::abs(h) > scene.planeTol) {
                    apAxis = nextNOut;
                    apTheta = 0.5f * static_cast<float>(M_PI) + 2e-3f;
                } else {
                    apAxis = Vec3f(1.0f, 0.0f, 0.0f);
                    apTheta = static_cast<float>(M_PI);
                }

                Vec3f clippedAxis;
                float clippedTheta = 0.0f;
                if (!intersectSphericalCaps(reflAxis, coneTheta, apAxis, apTheta, clippedAxis, clippedTheta))
                    continue;

                pathPlanes[order] = pid;
                imageChain[order + 1] = nextImg;
                self(self, order + 1, pid, std::max(maxPlaneOnPath, pid),
                     nextNOut, nextDOut, clippedAxis, clippedTheta, nextAtt);
            }
        };

        dfs(dfs, 1, p1, p1, nOut1, dOut1, axis1, theta1, maxAtt1);
    };

#ifdef _OPENMP
    std::vector<std::vector<ImageSource>> perPlaneResults(order1Limit);
    #pragma omp parallel for schedule(dynamic, 4)
    for (int p1 = 0; p1 < order1Limit; ++p1) {
        processTopBranch(p1, perPlaneResults[p1]);
    }
    for (int p1 = 0; p1 < order1Limit; ++p1) {
        for (auto& is : perPlaneResults[p1])
            valid.push_back(std::move(is));
    }
#else
    for (int p1 = 0; p1 < order1Limit; ++p1) {
        processTopBranch(p1, valid);
    }
#endif

    if (isCancelled && isCancelled())
        return {};

    return valid;
}

} // namespace prs
