#pragma once

#include "core/Types.h"
#include "core/Material.h"
#include "Wall.h"
#include "Bvh.h"

#include <array>
#include <functional>
#include <memory>
#include <vector>

namespace prs {

struct ImageSource {
    Vec3f position = Vec3f::Zero();
    std::array<float, NUM_FREQ_BANDS> attenuation = {1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f};
    float delay       = 0.0f;
    float distance    = 0.0f;
    float headCosPsi  = 0.0f;
    bool  hasHead     = false;
    int   order       = 0;
    std::vector<int> wallPath;
};

class ImageSourceMethod {
public:
    using CancelCallback = std::function<bool()>;

    ImageSourceMethod();
    ~ImageSourceMethod();

    // Per-order plane cap so high maxOrder remains fast on dense architectural meshes (>64 planes)
    // while keeping maxOrder=6 a strict superset of maxOrder=3 and allowing RayTracer to cover
    // every excluded specular path without double-counting or energy loss.
    static int activePlaneLimitForOrder(int order, int totalPlanes);

    void getPlaneMapping(const std::vector<Wall>& walls,
                         std::vector<int>& outWallToPlane,
                         int& outTotalPlanes);

    std::vector<ImageSource> compute(
        const Vec3f& sourcePos,
        const Vec3f& listenerPos,
        const std::vector<Wall>& walls,
        int maxOrder,
        const CancelCallback& isCancelled = nullptr,
        bool airAbsorption = false,
        float temperatureC = 20.0f,
        float humidityPct = 50.0f);

    std::vector<ImageSource> compute(
        const Vec3f& sourcePos,
        const Vec3f& listenerPos,
        const std::vector<Wall>& walls,
        const Bvh& bvh,
        int maxOrder,
        const CancelCallback& isCancelled = nullptr,
        bool airAbsorption = false,
        float temperatureC = 20.0f,
        float humidityPct = 50.0f);

    std::vector<ImageSource> compute(
        const Vec3f& sourcePos,
        const Vec3f& listenerPos,
        const std::vector<AcousticSurface>& surfaces,
        const Bvh& bvh,
        int maxOrder,
        const CancelCallback& isCancelled = nullptr,
        bool airAbsorption = false,
        float temperatureC = 20.0f,
        float humidityPct = 50.0f);

private:
    struct PlaneScene;
    std::shared_ptr<PlaneScene> cachedScene_;
    const Wall* cachedWallsPtr_ = nullptr;
    size_t cachedWallsCount_ = 0;

    const PlaneScene& getOrBuildScene(const std::vector<Wall>& walls);
};

} // namespace prs
