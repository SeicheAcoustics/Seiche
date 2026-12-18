#pragma once

#include "core/Types.h"
#include "core/Material.h"
#include "acoustics/Wall.h"

#include <vector>
#include <array>

namespace prs {

class MeshSimplifier {
public:
    // Simplify a wall list to targetCount triangles using QEM edge collapse.
    // surfaceIds maps each wall index to its surface group; collapses across
    // different surface groups are forbidden so material boundaries are preserved.
    static std::vector<Wall> simplify(const std::vector<Wall>& walls,
                                       const std::vector<int>& surfaceIds,
                                       int targetCount);

    struct Vertex {
        Vec3f pos;
        Eigen::Matrix4d quadric = Eigen::Matrix4d::Zero();
        std::vector<int> surfaceIds;
        bool boundary = false;
        int version = 0;
    };

private:
    struct Face {
        int v[3]{-1, -1, -1};
        int surfaceId = -1;
        std::array<float, NUM_FREQ_BANDS> absorption = {0.2f, 0.2f, 0.2f, 0.2f, 0.2f, 0.2f};
        float scattering = 0.1f;
        bool removed = false;
    };

    struct EdgeCollapse {
        int v0 = -1, v1 = -1;
        int ver0 = 0, ver1 = 0;
        Vec3f optimalPos = Vec3f::Zero();
        double cost = 0.0;

        bool operator>(const EdgeCollapse& o) const {
            if (cost != o.cost) return cost > o.cost;
            if (v0 != o.v0) return v0 > o.v0;
            return v1 > o.v1;
        }
    };

    static Eigen::Matrix4d computePlaneQuadric(const Vec3f& v0, const Vec3f& v1, const Vec3f& v2);
};

} // namespace prs
