#include <QtTest/QtTest>
#include <QTemporaryFile>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include "rendering/MeshData.h"
#include "rendering/MeshSimplifier.h"
#include "rendering/SurfaceGrouper.h"

using namespace prs;

static QByteArray createMinimalSTL() {
    // Single triangle STL: 80 header + 4 count + 50 per triangle
    QByteArray data(80, '\0');  // header
    uint32_t count = 1;
    data.append(reinterpret_cast<const char*>(&count), 4);

    float tri[12] = {
        0, 0, 1,    // normal
        0, 0, 0,    // v0
        1, 0, 0,    // v1
        0, 1, 0,    // v2
    };
    data.append(reinterpret_cast<const char*>(tri), 48);
    uint16_t attr = 0;
    data.append(reinterpret_cast<const char*>(&attr), 2);

    return data;
}

static QByteArray createBoxSTL(float jitter = 0.0f) {
    // 12 triangles forming a unit cube
    QByteArray data(80, '\0');
    uint32_t count = 12;
    data.append(reinterpret_cast<const char*>(&count), 4);

    auto addTri = [&](float nx, float ny, float nz,
                       float x0, float y0, float z0,
                       float x1, float y1, float z1,
                       float x2, float y2, float z2) {
        float tri[12] = {nx, ny, nz, x0, y0, z0, x1, y1, z1, x2, y2, z2};
        data.append(reinterpret_cast<const char*>(tri), 48);
        uint16_t attr = 0;
        data.append(reinterpret_cast<const char*>(&attr), 2);
    };

    // Front  (z=1)
    addTri(0,0,1, jitter,0,1, 1,0,1, 1,1,1);
    addTri(0,0,1, 0,0,1, 1,1,1, 0,1,1);
    // Back (z=0)
    addTri(0,0,-1, 1,0,0, 0,0,0, 0,1,0);
    addTri(0,0,-1, 1,0,0, 0,1,0, 1,1,0);
    // Right (x=1)
    addTri(1,0,0, 1,0,0, 1,0,1, 1,1,1);
    addTri(1,0,0, 1,0,0, 1,1,1, 1,1,0);
    // Left (x=0)
    addTri(-1,0,0, 0,0,1, 0,0,0, 0,1,0);
    addTri(-1,0,0, 0,0,1, 0,1,0, 0,1,1);
    // Top (y=1)
    addTri(0,1,0, 0,1,0, 1,1,0, 1,1,1);
    addTri(0,1,0, 0,1,0, 1,1,1, 0,1,1);
    // Bottom (y=0)
    addTri(0,-1,0, 0,0,1, 1,0,1, 1,0,0);
    addTri(0,-1,0, 0,0,1, 1,0,0, 0,0,0);

    return data;
}

class TestMesh : public QObject {
    Q_OBJECT
private slots:
    void testLoadSTL() {
        QTemporaryFile tmp;
        tmp.setAutoRemove(true);
        tmp.setFileTemplate(QDir::tempPath() + "/testXXXXXX.stl");
        QVERIFY(tmp.open());
        tmp.write(createMinimalSTL());
        tmp.close();

        MeshData mesh;
        QVERIFY(mesh.loadSTL(tmp.fileName()));
        QCOMPARE(mesh.triangleCount(), 1);
    }

    void testBoundsComputation() {
        QTemporaryFile tmp;
        tmp.setAutoRemove(true);
        tmp.setFileTemplate(QDir::tempPath() + "/testXXXXXX.stl");
        QVERIFY(tmp.open());
        tmp.write(createBoxSTL());
        tmp.close();

        MeshData mesh;
        QVERIFY(mesh.loadSTL(tmp.fileName()));
        QCOMPARE(mesh.triangleCount(), 12);

        Vec3f mn = mesh.minBound();
        Vec3f mx = mesh.maxBound();
        QVERIFY(mn.x() < 0.001f && mn.y() < 0.001f && mn.z() < 0.001f);
        QVERIFY(mx.x() > 0.999f && mx.y() > 0.999f && mx.z() > 0.999f);

        float diag = mesh.diagonalSize();
        QVERIFY(diag > 1.7f && diag < 1.8f);
    }

    void testSurfaceGrouping() {
        QTemporaryFile tmp;
        tmp.setAutoRemove(true);
        tmp.setFileTemplate(QDir::tempPath() + "/testXXXXXX.stl");
        QVERIFY(tmp.open());
        tmp.write(createBoxSTL());
        tmp.close();

        MeshData mesh;
        QVERIFY(mesh.loadSTL(tmp.fileName()));

        auto edges = SurfaceGrouper::computeFeatureEdges(mesh, 10.0f);
        QVERIFY(!edges.empty());

        auto surfaces = SurfaceGrouper::groupTrianglesIntoSurfaces(mesh, edges);
        QCOMPARE(static_cast<int>(surfaces.size()), 6);

        int totalTris = 0;
        for (auto& s : surfaces) totalTris += static_cast<int>(s.size());
        QCOMPARE(totalTris, 12);
    }

    void testObjMaterialNamesAndSurfaceSplit() {
        // A flat 2x1 strip: left square "wall", right square "door" (coplanar, shared edge).
        QTemporaryFile tmp;
        tmp.setFileTemplate(QDir::tempPath() + "/testXXXXXX.obj");
        QVERIFY(tmp.open());
        tmp.write("v 0 0 0\nv 1 0 0\nv 1 1 0\nv 0 1 0\nv 2 0 0\nv 2 1 0\n"
                  "f 1 2 3 4\n"
                  "usemtl mat_door oak\n"
                  "f 2 5 6 3\n");
        tmp.close();

        MeshData mesh;
        QVERIFY(mesh.load(tmp.fileName()));
        QCOMPARE(mesh.triangleCount(), 4);
        const auto& names = mesh.triangleMaterialNames();
        QCOMPARE(static_cast<int>(names.size()), 4);
        QCOMPARE(names[0], std::string());
        QCOMPARE(names[1], std::string());
        QCOMPARE(names[2], std::string("mat_door oak"));
        QCOMPARE(names[3], std::string("mat_door oak"));

        auto surfaces = SurfaceGrouper::groupTrianglesIntoSurfaces(
            mesh, SurfaceGrouper::computeFeatureEdges(mesh, 10.0f));
        QCOMPARE(static_cast<int>(surfaces.size()), 2);
    }

    void testObjNonManifoldTJunctionSplitsMaterials() {
        // Three triangles sharing edge (0,0,0)-(1,0,0) with three distinct materials (T-junction).
        QTemporaryFile tmp;
        tmp.setFileTemplate(QDir::tempPath() + "/testXXXXXX.obj");
        QVERIFY(tmp.open());
        tmp.write("v 0 0 0\nv 1 0 0\nv 0 1 0\nv 0 -1 0\nv 0 0 1\n"
                  "usemtl mat_floor\nf 1 2 3\n"
                  "usemtl mat_wall\nf 1 4 2\n"
                  "usemtl mat_baffle\nf 1 2 5\n");
        tmp.close();

        MeshData mesh;
        QVERIFY(mesh.load(tmp.fileName()));
        QCOMPARE(mesh.triangleCount(), 3);
        const auto& names = mesh.triangleMaterialNames();
        const auto surfaces = SurfaceGrouper::groupTrianglesIntoSurfaces(
            mesh, SurfaceGrouper::computeFeatureEdges(mesh, 10.0f));
        QCOMPARE(static_cast<int>(surfaces.size()), 3);
        for (const auto& s : surfaces) {
            QCOMPARE(static_cast<int>(s.size()), 1);
            const std::string& firstMat = names[*s.begin()];
            for (int ti : s)
                QCOMPARE(names[ti], firstMat);
        }
    }

    void testStlHasNoMaterialNames() {
        QTemporaryFile tmp;
        tmp.setFileTemplate(QDir::tempPath() + "/testXXXXXX.stl");
        QVERIFY(tmp.open());
        tmp.write(createBoxSTL());
        tmp.close();

        MeshData mesh;
        QVERIFY(mesh.loadSTL(tmp.fileName()));
        QVERIFY(mesh.triangleMaterialNames().empty());
    }

    void testIsClosedBox() {
        QTemporaryFile tmp;
        tmp.setAutoRemove(true);
        tmp.setFileTemplate(QDir::tempPath() + "/testXXXXXX.stl");
        QVERIFY(tmp.open());
        tmp.write(createBoxSTL());
        tmp.close();

        MeshData mesh;
        QVERIFY(mesh.loadSTL(tmp.fileName()));
        QVERIFY(mesh.isClosed());
        QCOMPARE(mesh.boundaryEdgeCount(), 0);
    }

    void testIsClosedBoxWithFloatNoise() {
        // Shared vertex off by 1e-7 (exporter rounding) must still count as closed.
        QTemporaryFile tmp;
        tmp.setAutoRemove(true);
        tmp.setFileTemplate(QDir::tempPath() + "/testXXXXXX.stl");
        QVERIFY(tmp.open());
        tmp.write(createBoxSTL(1e-7f));
        tmp.close();

        MeshData mesh;
        QVERIFY(mesh.loadSTL(tmp.fileName()));
        QCOMPARE(mesh.boundaryEdgeCount(), 0);
    }

    void testIsOpenSingleTriangle() {
        QTemporaryFile tmp;
        tmp.setAutoRemove(true);
        tmp.setFileTemplate(QDir::tempPath() + "/testXXXXXX.stl");
        QVERIFY(tmp.open());
        tmp.write(createMinimalSTL());
        tmp.close();

        MeshData mesh;
        QVERIFY(mesh.loadSTL(tmp.fileName()));
        QVERIFY(!mesh.isClosed());
        QVERIFY(mesh.boundaryEdgeCount() > 0);
    }

    void testFilePath() {
        QTemporaryFile tmp;
        tmp.setAutoRemove(true);
        tmp.setFileTemplate(QDir::tempPath() + "/testXXXXXX.stl");
        QVERIFY(tmp.open());
        tmp.write(createMinimalSTL());
        tmp.close();

        MeshData mesh;
        mesh.loadSTL(tmp.fileName());
        QCOMPARE(mesh.filePath(), tmp.fileName());
    }

    void testMeshSimplifierPreservesSubdividedBoxGeometry() {
        // 22x15x9 m hall subdivided 10x10 per face (1200 tris), matching T1.12.
        constexpr float lx = 22.0f, ly = 15.0f, lz = 9.0f;
        constexpr int n = 10;
        std::vector<Wall> walls;
        std::vector<int> surfaceIds;

        auto emitFace = [&](int sid, const Vec3f& o, const Vec3f& u, const Vec3f& v) {
            for (int i = 0; i < n; ++i) {
                for (int j = 0; j < n; ++j) {
                    float u0 = float(i) / n, u1 = float(i + 1) / n;
                    float v0 = float(j) / n, v1 = float(j + 1) / n;
                    Vec3f p00 = o + u * u0 + v * v0;
                    Vec3f p10 = o + u * u1 + v * v0;
                    Vec3f p11 = o + u * u1 + v * v1;
                    Vec3f p01 = o + u * u0 + v * v1;
                    auto pushTri = [&](const Vec3f& a, const Vec3f& b, const Vec3f& c) {
                        Wall w;
                        w.triangle.v0 = a; w.triangle.v1 = b; w.triangle.v2 = c;
                        w.triangle.normal = (b - a).cross(c - a).normalized();
                        walls.push_back(w);
                        surfaceIds.push_back(sid);
                    };
                    pushTri(p00, p10, p11);
                    pushTri(p00, p11, p01);
                }
            }
        };

        // Inward-facing normals (same convention as tier1_analytical.py)
        emitFace(0, {0, 0, 0},  {lx, 0, 0}, {0, ly, 0});
        emitFace(1, {0, 0, lz}, {0, ly, 0}, {lx, 0, 0});
        emitFace(2, {0, 0, 0},  {0, 0, lz}, {lx, 0, 0});
        emitFace(3, {0, ly, 0}, {lx, 0, 0}, {0, 0, lz});
        emitFace(4, {0, 0, 0},  {0, ly, 0}, {0, 0, lz});
        emitFace(5, {lx, 0, 0}, {0, 0, lz}, {0, ly, 0});

        QCOMPARE(static_cast<int>(walls.size()), 1200);
        auto simplified = MeshSimplifier::simplify(walls, surfaceIds, 500);
        QVERIFY2(simplified.size() <= 500 && simplified.size() >= 12,
                 qPrintable(QString("Unexpected simplified size: %1").arg(simplified.size())));

        double totalArea = 0.0;
        double signedVol = 0.0;
        for (const auto& w : simplified) {
            const Vec3f pts[3] = {w.triangle.v0, w.triangle.v1, w.triangle.v2};
            for (const Vec3f& p : pts) {
                QVERIFY(std::isfinite(p.x()) && std::isfinite(p.y()) && std::isfinite(p.z()));
                QVERIFY2(p.x() >= -1e-4f && p.x() <= lx + 1e-4f &&
                         p.y() >= -1e-4f && p.y() <= ly + 1e-4f &&
                         p.z() >= -1e-4f && p.z() <= lz + 1e-4f,
                         qPrintable(QString("Vertex out of box: (%1,%2,%3)").arg(p.x()).arg(p.y()).arg(p.z())));
                float planeDist = std::min({std::abs(p.x()), std::abs(lx - p.x()),
                                            std::abs(p.y()), std::abs(ly - p.y()),
                                            std::abs(p.z()), std::abs(lz - p.z())});
                QVERIFY2(planeDist < 1e-4f,
                         qPrintable(QString("Vertex drifted off wall plane by %1 m").arg(planeDist)));
            }
            totalArea += w.area();
            Eigen::Vector3d a = w.triangle.v0.cast<double>();
            Eigen::Vector3d b = w.triangle.v1.cast<double>();
            Eigen::Vector3d c = w.triangle.v2.cast<double>();
            signedVol += a.dot(b.cross(c)) / 6.0;
        }

        const double expectedArea = 2.0 * (lx * ly + lx * lz + ly * lz);
        const double expectedVol = double(lx) * ly * lz;
        QVERIFY2(std::abs(totalArea - expectedArea) < 1e-2,
                 qPrintable(QString("Area drift: got %1 expected %2").arg(totalArea).arg(expectedArea)));
        QVERIFY2(std::abs(std::abs(signedVol) - expectedVol) < 1e-1,
                 qPrintable(QString("Volume drift (holes or flipped faces): got %1 expected %2")
                                .arg(std::abs(signedVol)).arg(expectedVol)));
    }

    void testEmptyAndTruncatedStlRejected() {
        QTemporaryFile emptyTmp;
        emptyTmp.setAutoRemove(true);
        emptyTmp.setFileTemplate(QDir::tempPath() + "/emptyXXXXXX.stl");
        QVERIFY(emptyTmp.open());
        QByteArray header(84, '\0');
        emptyTmp.write(header);
        emptyTmp.close();

        MeshData mesh;
        QVERIFY(!mesh.loadSTL(emptyTmp.fileName()));

        // Valid box loaded, then failed load must preserve it
        QTemporaryFile boxTmp;
        boxTmp.setAutoRemove(true);
        boxTmp.setFileTemplate(QDir::tempPath() + "/boxXXXXXX.stl");
        QVERIFY(boxTmp.open());
        boxTmp.write(createBoxSTL());
        boxTmp.close();
        QVERIFY(mesh.loadSTL(boxTmp.fileName()));
        const int origCount = mesh.triangleCount();
        QVERIFY(origCount > 0);

        QTemporaryFile badObj;
        badObj.setAutoRemove(true);
        badObj.setFileTemplate(QDir::tempPath() + "/badXXXXXX.obj");
        QVERIFY(badObj.open());
        badObj.write("# empty obj\n");
        badObj.close();
        QVERIFY(!mesh.loadOBJ(badObj.fileName()));
        QCOMPARE(mesh.triangleCount(), origCount);
    }

    void testZeroNormalStlRecomputed() {
        QByteArray data(84 + 50, '\0');
        uint32_t count = 1;
        std::memcpy(data.data() + 80, &count, 4);
        float tri[12] = {
            0, 0, 0,        // zero normal
            0, 0, 0,
            1, 0, 0,
            0, 1, 0
        };
        std::memcpy(data.data() + 84, tri, sizeof(tri));

        QTemporaryFile tmp;
        tmp.setAutoRemove(true);
        tmp.setFileTemplate(QDir::tempPath() + "/zeronormXXXXXX.stl");
        QVERIFY(tmp.open());
        tmp.write(data);
        tmp.close();

        MeshData mesh;
        QVERIFY(mesh.loadSTL(tmp.fileName()));
        QVERIFY(mesh.triangles()[0].normal.norm() > 0.99f);
        QVERIFY(std::abs(mesh.triangles()[0].normal.z() - 1.0f) < 1e-4f);
    }
};

QTEST_MAIN(TestMesh)
#include "test_mesh.moc"
