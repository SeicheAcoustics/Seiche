#include "MeshSimplifier.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <numeric>
#include <queue>
#include <set>
#include <tuple>

namespace prs {

namespace {

using EdgeKey = std::pair<int, int>;

EdgeKey makeEdgeKey(int a, int b) {
    return a < b ? EdgeKey{a, b} : EdgeKey{b, a};
}

int findOrCreateVertex(std::vector<MeshSimplifier::Vertex>& verts,
                       std::map<std::tuple<float, float, float>, int>& vertexMap,
                       const Vec3f& pos) {
    // Normalize -0.0f to +0.0f so coincident vertices map identically everywhere.
    auto key = std::make_tuple(pos.x() + 0.0f, pos.y() + 0.0f, pos.z() + 0.0f);
    auto it = vertexMap.find(key);
    if (it != vertexMap.end()) return it->second;
    int idx = static_cast<int>(verts.size());
    MeshSimplifier::Vertex v;
    v.pos = pos;
    verts.push_back(v);
    vertexMap[key] = idx;
    return idx;
}

void insertSortedUnique(std::vector<int>& vec, int val) {
    auto it = std::lower_bound(vec.begin(), vec.end(), val);
    if (it == vec.end() || *it != val)
        vec.insert(it, val);
}

bool isSubset(const std::vector<int>& sub, const std::vector<int>& sup) {
    return std::includes(sup.begin(), sup.end(), sub.begin(), sub.end());
}

} // namespace

Eigen::Matrix4d MeshSimplifier::computePlaneQuadric(const Vec3f& v0, const Vec3f& v1, const Vec3f& v2) {
    Eigen::Vector3d a = v0.cast<double>();
    Eigen::Vector3d b = v1.cast<double>();
    Eigen::Vector3d c = v2.cast<double>();
    Eigen::Vector3d n = (b - a).cross(c - a);
    double area = n.norm();
    if (area < 1e-12) return Eigen::Matrix4d::Zero();
    n /= area;
    double d = -n.dot(a);
    Eigen::Vector4d p(n.x(), n.y(), n.z(), d);
    return p * p.transpose();
}

std::vector<Wall> MeshSimplifier::simplify(const std::vector<Wall>& walls,
                                            const std::vector<int>& surfaceIds,
                                            int targetCount) {
    if (static_cast<int>(walls.size()) <= targetCount)
        return walls;

    // Build indexed mesh
    std::vector<Vertex> verts;
    std::vector<Face> faces;
    std::map<std::tuple<float, float, float>, int> vertexMap;

    for (int i = 0; i < static_cast<int>(walls.size()); ++i) {
        const auto& tri = walls[i].triangle;
        int sid = (i < static_cast<int>(surfaceIds.size())) ? surfaceIds[i] : 0;
        int vi0 = findOrCreateVertex(verts, vertexMap, tri.v0);
        int vi1 = findOrCreateVertex(verts, vertexMap, tri.v1);
        int vi2 = findOrCreateVertex(verts, vertexMap, tri.v2);
        if (vi0 == vi1 || vi1 == vi2 || vi2 == vi0)
            continue;

        Face f;
        f.v[0] = vi0; f.v[1] = vi1; f.v[2] = vi2;
        f.surfaceId = sid;
        f.absorption = walls[i].absorption;
        f.scattering = walls[i].scattering;
        faces.push_back(f);
    }

    // Build per-vertex face adjacency (sorted sets for deterministic cross-platform order)
    std::vector<std::set<int>> vertFaces(verts.size());
    for (int fi = 0; fi < static_cast<int>(faces.size()); ++fi) {
        for (int k = 0; k < 3; ++k) {
            int vi = faces[fi].v[k];
            vertFaces[vi].insert(fi);
            insertSortedUnique(verts[vi].surfaceIds, faces[fi].surfaceId);
        }
    }

    // Compute vertex quadrics from adjacent faces in double precision
    for (int fi = 0; fi < static_cast<int>(faces.size()); ++fi) {
        auto Q = computePlaneQuadric(
            verts[faces[fi].v[0]].pos,
            verts[faces[fi].v[1]].pos,
            verts[faces[fi].v[2]].pos);
        for (int k = 0; k < 3; ++k)
            verts[faces[fi].v[k]].quadric += Q;
    }

    // Detect boundary vertices (edges with only one adjacent face)
    std::map<EdgeKey, int> edgeFaceCount;
    for (int fi = 0; fi < static_cast<int>(faces.size()); ++fi) {
        for (int k = 0; k < 3; ++k) {
            auto ek = makeEdgeKey(faces[fi].v[k], faces[fi].v[(k + 1) % 3]);
            edgeFaceCount[ek]++;
        }
    }
    for (const auto& [ek, cnt] : edgeFaceCount) {
        if (cnt == 1) {
            verts[ek.first].boundary = true;
            verts[ek.second].boundary = true;
        }
    }

    // Evaluate edge collapse cost and optimal position
    auto evaluateCollapse = [&](int v0, int v1) -> EdgeCollapse {
        EdgeCollapse ec;
        ec.v0 = v0;
        ec.v1 = v1;
        ec.ver0 = verts[v0].version;
        ec.ver1 = verts[v1].version;
        ec.cost = std::numeric_limits<double>::max();

        // Surface-group preservation: only allow collapsing when one vertex's incident surface
        // set is a subset of the other's. If strictly a subset, pin the collapse to the higher-order
        // feature vertex (crease/corner/material seam) so boundaries and corners never drift.
        const bool s0SubS1 = isSubset(verts[v0].surfaceIds, verts[v1].surfaceIds);
        const bool s1SubS0 = isSubset(verts[v1].surfaceIds, verts[v0].surfaceIds);
        if (!s0SubS1 && !s1SubS0)
            return ec;

        bool pinToV0 = s1SubS0 && !s0SubS1;
        bool pinToV1 = s0SubS1 && !s1SubS0;
        if (verts[v0].boundary && !verts[v1].boundary) pinToV0 = true;
        if (verts[v1].boundary && !verts[v0].boundary) pinToV1 = true;
        if (pinToV0 && pinToV1)
            return ec;

        const Eigen::Matrix4d Q = verts[v0].quadric + verts[v1].quadric;
        auto evalQuadric = [&](const Eigen::Vector3d& p) -> double {
            Eigen::Vector4d v(p.x(), p.y(), p.z(), 1.0);
            double val = v.transpose() * Q * v;
            return (std::isfinite(val) && val > 0.0) ? val : 0.0;
        };

        const Eigen::Vector3d p0 = verts[v0].pos.cast<double>();
        const Eigen::Vector3d p1 = verts[v1].pos.cast<double>();
        const Eigen::Vector3d mid = 0.5 * (p0 + p1);

        Eigen::Vector3d bestPos = mid;
        double bestErr = std::numeric_limits<double>::max();

        if (pinToV0) {
            bestPos = p0;
            bestErr = evalQuadric(p0);
        } else if (pinToV1) {
            bestPos = p1;
            bestErr = evalQuadric(p1);
        } else {
            // Evaluate midpoint and endpoints first (safe fallback for rank-1/rank-2 quadrics)
            for (const Eigen::Vector3d& cand : {mid, p0, p1}) {
                double err = evalQuadric(cand);
                if (err < bestErr) {
                    bestErr = err;
                    bestPos = cand;
                }
            }

            // For strictly interior non-boundary vertices, also try the optimal 3x3 QEM solve
            // when the upper-left Hessian is well-conditioned and the solution stays near the edge.
            const bool isSeamOrBoundary = verts[v0].boundary || verts[v1].boundary
                                       || verts[v0].surfaceIds.size() > 1
                                       || verts[v1].surfaceIds.size() > 1;
            if (!isSeamOrBoundary) {
                const Eigen::Matrix3d A = Q.block<3, 3>(0, 0);
                const Eigen::Vector3d b = Q.block<3, 1>(0, 3);
                const double scale = A.trace() / 3.0;
                const double det = A.determinant();
                if (scale > 1e-12 && std::abs(det) > 1e-6 * scale * scale * scale) {
                    Eigen::Vector3d opt = A.ldlt().solve(-b);
                    const double edgeLenSq = (p1 - p0).squaredNorm();
                    if (opt.allFinite() && (opt - mid).squaredNorm() <= 4.0 * std::max(edgeLenSq, 1e-12)) {
                        double err = evalQuadric(opt);
                        if (err + 1e-12 < bestErr) {
                            bestErr = err;
                            bestPos = opt;
                        }
                    }
                }
            }
        }

        const bool hasBoundary = verts[v0].boundary || verts[v1].boundary;
        const bool hasSeam = (verts[v0].surfaceIds.size() > 1) || (verts[v1].surfaceIds.size() > 1);
        const double penalty = hasBoundary ? 100.0 : 1.0;
        // Prefer collapsing pure interior edges before seam/crease or boundary edges when cost == 0.
        const double tieBreak = (hasBoundary ? 1e-7 : 0.0) + (hasSeam ? 1e-9 : 0.0);

        ec.optimalPos = bestPos.cast<float>();
        ec.cost = bestErr * penalty + tieBreak;
        return ec;
    };

    // Build priority queue deterministically
    std::priority_queue<EdgeCollapse, std::vector<EdgeCollapse>, std::greater<EdgeCollapse>> pq;
    std::set<EdgeKey> insertedEdges;

    for (int fi = 0; fi < static_cast<int>(faces.size()); ++fi) {
        for (int k = 0; k < 3; ++k) {
            auto ek = makeEdgeKey(faces[fi].v[k], faces[fi].v[(k + 1) % 3]);
            if (insertedEdges.insert(ek).second) {
                auto ec = evaluateCollapse(ek.first, ek.second);
                if (ec.cost < std::numeric_limits<double>::max())
                    pq.push(ec);
            }
        }
    }

    // Iteratively collapse edges
    std::vector<int> remap(verts.size());
    std::iota(remap.begin(), remap.end(), 0);

    auto findRoot = [&](int v) {
        while (remap[v] != v) v = remap[v];
        return v;
    };

    // Reject collapses that invert/degenerate any surviving adjacent triangle or fold two
    // distinct faces onto the same 3 vertices (which would pinch a closed room shell flat).
    auto wouldCorruptTopologyOrNormals = [&](int rv0, int rv1, const Vec3f& newPos) -> bool {
        const Eigen::Vector3d pNew = newPos.cast<double>();

        // Collect opposite edges of surviving faces around rv0 to detect duplicate faces.
        std::set<EdgeKey> rv0OppEdges;
        auto checkFace = [&](int fi, bool recordRv0Opp) -> bool {
            if (faces[fi].removed) return false;
            int a = findRoot(faces[fi].v[0]);
            int b = findRoot(faces[fi].v[1]);
            int c = findRoot(faces[fi].v[2]);
            if (a == b || b == c || c == a) return false;

            const bool has0 = (a == rv0 || b == rv0 || c == rv0);
            const bool has1 = (a == rv1 || b == rv1 || c == rv1);
            if (has0 && has1) return false; // This face is removed by the collapse.

            if (recordRv0Opp) {
                int o1 = (a == rv0) ? b : a;
                int o2 = (c == rv0) ? b : c;
                rv0OppEdges.insert(makeEdgeKey(o1, o2));
            } else {
                int o1 = (a == rv1) ? b : a;
                int o2 = (c == rv1) ? b : c;
                if (rv0OppEdges.count(makeEdgeKey(o1, o2)))
                    return true; // Would collapse two distinct faces onto identical vertices.
            }

            const Eigen::Vector3d pa = verts[a].pos.cast<double>();
            const Eigen::Vector3d pb = verts[b].pos.cast<double>();
            const Eigen::Vector3d pc = verts[c].pos.cast<double>();
            const Eigen::Vector3d oldN = (pb - pa).cross(pc - pa);
            const double oldLen = oldN.norm();

            const Eigen::Vector3d qa = (a == rv0 || a == rv1) ? pNew : pa;
            const Eigen::Vector3d qb = (b == rv0 || b == rv1) ? pNew : pb;
            const Eigen::Vector3d qc = (c == rv0 || c == rv1) ? pNew : pc;
            const Eigen::Vector3d newN = (qb - qa).cross(qc - qa);
            const double newLen = newN.norm();

            if (newLen < 1e-10)
                return true;
            if (oldLen > 1e-10 && oldN.dot(newN) <= 0.2 * oldLen * newLen)
                return true;
            return false;
        };

        for (int fi : vertFaces[rv0]) {
            if (checkFace(fi, true)) return true;
        }
        for (int fi : vertFaces[rv1]) {
            if (checkFace(fi, false)) return true;
        }
        return false;
    };

    int activeFaces = static_cast<int>(faces.size());

    while (activeFaces > targetCount && !pq.empty()) {
        auto ec = pq.top();
        pq.pop();

        int rv0 = findRoot(ec.v0);
        int rv1 = findRoot(ec.v1);
        if (rv0 == rv1) continue;

        // Skip stale queue entries whose endpoints were already remapped or moved.
        if (rv0 != ec.v0 || rv1 != ec.v1 ||
            verts[rv0].version != ec.ver0 || verts[rv1].version != ec.ver1) {
            continue;
        }

        if (wouldCorruptTopologyOrNormals(rv0, rv1, ec.optimalPos))
            continue;

        // Collapse rv1 into rv0
        remap[rv1] = rv0;
        verts[rv0].pos = ec.optimalPos;
        verts[rv0].quadric = verts[rv0].quadric + verts[rv1].quadric;
        verts[rv0].version++;
        if (verts[rv1].boundary) verts[rv0].boundary = true;
        for (int sid : verts[rv1].surfaceIds)
            insertSortedUnique(verts[rv0].surfaceIds, sid);

        // Update faces and collect edges incident to rv0 for re-evaluation
        for (int fi : vertFaces[rv1]) {
            if (!faces[fi].removed)
                vertFaces[rv0].insert(fi);
        }
        vertFaces[rv1].clear();

        std::set<EdgeKey> newEdges;
        for (auto it = vertFaces[rv0].begin(); it != vertFaces[rv0].end(); ) {
            int fi = *it;
            if (faces[fi].removed) {
                it = vertFaces[rv0].erase(it);
                continue;
            }
            for (int k = 0; k < 3; ++k)
                faces[fi].v[k] = findRoot(faces[fi].v[k]);

            // Degenerate face check
            if (faces[fi].v[0] == faces[fi].v[1] ||
                faces[fi].v[1] == faces[fi].v[2] ||
                faces[fi].v[2] == faces[fi].v[0]) {
                faces[fi].removed = true;
                activeFaces--;
                it = vertFaces[rv0].erase(it);
                continue;
            }

            for (int k = 0; k < 3; ++k) {
                int a = faces[fi].v[k];
                int b = faces[fi].v[(k + 1) % 3];
                if (a == rv0 || b == rv0)
                    newEdges.insert(makeEdgeKey(a, b));
            }
            ++it;
        }

        for (const auto& ek : newEdges) {
            auto newEc = evaluateCollapse(ek.first, ek.second);
            if (newEc.cost < std::numeric_limits<double>::max())
                pq.push(newEc);
        }
    }

    // Rebuild wall list from surviving faces
    std::vector<Wall> result;
    result.reserve(activeFaces);
    for (auto& f : faces) {
        if (f.removed) continue;
        int a = findRoot(f.v[0]);
        int b = findRoot(f.v[1]);
        int c = findRoot(f.v[2]);
        if (a == b || b == c || c == a) continue;

        Wall w;
        w.triangle.v0 = verts[a].pos;
        w.triangle.v1 = verts[b].pos;
        w.triangle.v2 = verts[c].pos;
        Vec3f e1 = w.triangle.v1 - w.triangle.v0;
        Vec3f e2 = w.triangle.v2 - w.triangle.v0;
        w.triangle.normal = e1.cross(e2).normalized();
        w.absorption = f.absorption;
        w.scattering = f.scattering;

        if (w.area() > 1e-8f)
            result.push_back(w);
    }

    return result;
}

} // namespace prs
