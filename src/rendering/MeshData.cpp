#include "MeshData.h"

#include <QFile>
#include <QFileInfo>
#include <QDataStream>
#include <QTextStream>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <map>
#include <sstream>

namespace prs {

bool MeshData::load(const QString& filepath) {
    QString ext = QFileInfo(filepath).suffix().toLower();
    if (ext == "obj")
        return loadOBJ(filepath);
    return loadSTL(filepath);
}

bool MeshData::loadSTL(const QString& filepath) {
    QFile file(filepath);
    if (!file.open(QIODevice::ReadOnly)) return false;

    QByteArray data = file.readAll();
    file.close();

    if (data.size() < 84) return false;

    const char* ptr = data.constData();

    // Skip 80-byte header
    ptr += 80;

    uint32_t numTriangles = 0;
    std::memcpy(&numTriangles, ptr, sizeof(numTriangles));
    ptr += 4;

    if (numTriangles == 0) return false;
    size_t expectedSize = 84 + static_cast<size_t>(numTriangles) * 50;
    if (static_cast<size_t>(data.size()) < expectedSize) return false;

    std::vector<Triangle> parsed;
    parsed.reserve(numTriangles);

    for (uint32_t i = 0; i < numTriangles; ++i) {
        float fp[12];
        std::memcpy(fp, ptr, sizeof(fp));

        Triangle tri;
        tri.normal = Vec3f(fp[0], fp[1], fp[2]);
        tri.v0     = Vec3f(fp[3], fp[4], fp[5]);
        tri.v1     = Vec3f(fp[6], fp[7], fp[8]);
        tri.v2     = Vec3f(fp[9], fp[10], fp[11]);

        if (!tri.v0.allFinite() || !tri.v1.allFinite() || !tri.v2.allFinite())
            return false;

        if (!tri.normal.allFinite() || tri.normal.squaredNorm() < 1e-12f) {
            Vec3f e1 = tri.v1 - tri.v0;
            Vec3f e2 = tri.v2 - tri.v0;
            Vec3f computed = e1.cross(e2);
            float len = computed.norm();
            tri.normal = (len > 1e-12f) ? (computed / len) : Vec3f(0.0f, 0.0f, 1.0f);
        }

        parsed.push_back(tri);

        // 12 floats (48 bytes) + 2-byte attribute
        ptr += 50;
    }

    // Check bounding box size before committing
    Vec3f lo = parsed[0].v0, hi = parsed[0].v0;
    for (const auto& tri : parsed) {
        for (const Vec3f* v : {&tri.v0, &tri.v1, &tri.v2}) {
            lo = lo.cwiseMin(*v);
            hi = hi.cwiseMax(*v);
        }
    }
    if ((hi - lo).norm() <= 1e-6f) return false;

    triangles_ = std::move(parsed);
    triangleMaterialNames_.clear();
    filePath_ = filepath;
    computeBounds();
    weldVertices();
    return true;
}

bool MeshData::loadOBJ(const QString& filepath) {
    QFile file(filepath);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
        return false;

    std::vector<Vec3f> vertices;
    std::string currentMaterialName;
    std::vector<Triangle> parsed;
    std::vector<std::string> parsedMaterials;

    QTextStream in(&file);
    while (!in.atEnd()) {
        QString line = in.readLine().trimmed();
        if (line.isEmpty() || line[0] == '#')
            continue;

        std::string sline = line.toStdString();
        std::istringstream iss(sline);
        std::string token;
        iss >> token;

        if (token == "usemtl") {
            std::getline(iss >> std::ws, currentMaterialName);
        } else if (token == "v") {
            float x, y, z;
            if (iss >> x >> y >> z && std::isfinite(x) && std::isfinite(y) && std::isfinite(z))
                vertices.emplace_back(x, y, z);
        } else if (token == "f") {
            std::vector<int> faceIndices;
            std::string vert;
            while (iss >> vert) {
                int idx = 0;
                std::istringstream vis(vert);
                vis >> idx;
                if (idx > 0)
                    faceIndices.push_back(idx - 1);
                else if (idx < 0)
                    faceIndices.push_back(static_cast<int>(vertices.size()) + idx);
            }

            // Triangulate convex polygon (fan from first vertex)
            for (size_t i = 2; i < faceIndices.size(); ++i) {
                int i0 = faceIndices[0];
                int i1 = faceIndices[i - 1];
                int i2 = faceIndices[i];
                if (i0 < 0 || i0 >= static_cast<int>(vertices.size()) ||
                    i1 < 0 || i1 >= static_cast<int>(vertices.size()) ||
                    i2 < 0 || i2 >= static_cast<int>(vertices.size()))
                    continue;

                Triangle tri;
                tri.v0 = vertices[i0];
                tri.v1 = vertices[i1];
                tri.v2 = vertices[i2];
                Vec3f e1 = tri.v1 - tri.v0;
                Vec3f e2 = tri.v2 - tri.v0;
                tri.normal = e1.cross(e2);
                float len = tri.normal.norm();
                if (len > 1e-8f)
                    tri.normal /= len;
                else
                    tri.normal = Vec3f(0.0f, 0.0f, 1.0f);
                parsed.push_back(tri);
                parsedMaterials.push_back(currentMaterialName);
            }
        }
    }

    if (parsed.empty())
        return false;

    Vec3f lo = parsed[0].v0, hi = parsed[0].v0;
    for (const auto& tri : parsed) {
        for (const Vec3f* v : {&tri.v0, &tri.v1, &tri.v2}) {
            lo = lo.cwiseMin(*v);
            hi = hi.cwiseMax(*v);
        }
    }
    if ((hi - lo).norm() <= 1e-6f) return false;

    triangles_ = std::move(parsed);
    triangleMaterialNames_ = std::move(parsedMaterials);
    filePath_ = filepath;
    computeBounds();
    weldVertices();
    return true;
}

void MeshData::computeBounds() {
    if (triangles_.empty()) {
        center_ = Vec3f::Zero();
        min_ = max_ = Vec3f::Zero();
        size_ = 0.0f;
        return;
    }

    min_ = Vec3f(std::numeric_limits<float>::max(),
                 std::numeric_limits<float>::max(),
                 std::numeric_limits<float>::max());
    max_ = Vec3f(std::numeric_limits<float>::lowest(),
                 std::numeric_limits<float>::lowest(),
                 std::numeric_limits<float>::lowest());

    for (auto& tri : triangles_) {
        for (const Vec3f* v : {&tri.v0, &tri.v1, &tri.v2}) {
            min_ = min_.cwiseMin(*v);
            max_ = max_.cwiseMax(*v);
        }
    }

    center_ = (min_ + max_) * 0.5f;
    size_   = (max_ - min_).norm();
}

// Exported meshes often carry float noise on shared vertices, so exact-match edge
// lookups (boundaryEdgeCount, SurfaceGrouper) see false open edges. Snap to a grid
// relative to the model size so coincident vertices compare equal.
// shortcut: grid snap can split two points straddling a cell edge; upgrade to spatial-hash weld if false warnings persist
void MeshData::weldVertices() {
    if (size_ <= 0.0f) return;
    const float eps = size_ * 1e-6f;
    for (auto& tri : triangles_)
        for (Vec3f* v : {&tri.v0, &tri.v1, &tri.v2})
            *v = (*v / eps).array().round().matrix() * eps;
    computeBounds();
}

int MeshData::boundaryEdgeCount() const {
    if (triangles_.empty()) return 0;

    std::map<Edge, int> edgeFaceCount;
    for (const auto& tri : triangles_) {
        const Vec3f* verts[3] = {&tri.v0, &tri.v1, &tri.v2};
        for (int j = 0; j < 3; ++j) {
            Edge e = makeEdge(*verts[j], *verts[(j + 1) % 3]);
            edgeFaceCount[e]++;
        }
    }

    int boundary = 0;
    for (const auto& [edge, count] : edgeFaceCount) {
        if (count != 2) ++boundary;
    }
    return boundary;
}

bool MeshData::isClosed() const {
    return !triangles_.empty() && boundaryEdgeCount() == 0;
}

std::vector<Vec3f> MeshData::flatVertices() const {
    std::vector<Vec3f> verts;
    verts.reserve(triangles_.size() * 3);
    for (auto& tri : triangles_) {
        verts.push_back(tri.v0);
        verts.push_back(tri.v1);
        verts.push_back(tri.v2);
    }
    return verts;
}

std::vector<Vec3f> MeshData::scaledFlatVertices(float scaleFactor) const {
    auto verts = flatVertices();
    for (auto& v : verts) v *= scaleFactor;
    return verts;
}

} // namespace prs
