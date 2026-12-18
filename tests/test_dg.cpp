#include <QtTest/QtTest>
#include <QElapsedTimer>
#include "acoustics/Bvh.h"
#include "acoustics/dg/DGAcoustics2D.h"
#include "acoustics/dg/DGAcoustics3D.h"
#include "acoustics/dg/DGBasis2D.h"
#include "acoustics/dg/DGBasis3D.h"
#include "acoustics/dg/DGGpuCompute.h"
#include "acoustics/dg/DGMesh2D.h"
#include "acoustics/dg/DGMesh3D.h"
#include "acoustics/dg/DGSolver.h"
#include "TestFixtures.h"

using namespace prs;
using namespace prs::test;

namespace {

double polygonArea(const std::vector<dg::Vec2d>& vertices) {
    double twiceArea = 0.0;
    for (size_t i = 0; i < vertices.size(); ++i) {
        const auto& a = vertices[i];
        const auto& b = vertices[(i + 1) % vertices.size()];
        twiceArea += a.x() * b.y() - b.x() * a.y();
    }
    return std::abs(twiceArea) / 2.0;
}

dg::RoomPolygon2D squareRoom(double side) {
    dg::RoomPolygon2D room;
    room.vertices = {{0, 0}, {side, 0}, {side, side}, {0, side}};
    room.edgeAbsorption.assign(4, 0.2);
    room.edgeScattering.assign(4, 0.1);
    return room;
}

// Index of the first sample whose magnitude is the largest within [0, windowEnd).
int peakIndex(const std::vector<float>& signal, size_t windowEnd) {
    int best = 0;
    for (size_t i = 0; i < (std::min)(windowEnd, signal.size()); ++i)
        if (std::abs(signal[i]) > std::abs(signal[best])) best = static_cast<int>(i);
    return best;
}

double zAt(const dg::Mesh2D&, int) { return 0.0; }
double zAt(const dg::Mesh3D& mesh, int flatNodeIndex) { return mesh.z.data()[flatNodeIndex]; }
double normalZ(const dg::Mesh2D&, int, int) { return 0.0; }
double normalZ(const dg::Mesh3D& mesh, int faceNode, int element) { return mesh.nz(faceNode, element); }

// Connectivity/geometry failures return -1 from the helper below.
// Shared mesh invariants for 2D and 3D: neighbours are mutual, face nodes coincide with their partner,
// normals are unit length and Jacobians are positive. Returns how many face-node normals point into
// their element instead of out of it (0 for a correct mesh).
template <typename Mesh>
int verifyMeshConnectivity(const Mesh& mesh, int Np, int Nfp, int Nfaces) {
    int inwardNormals = 0;
    const int totalFaceNodes = Nfp * Nfaces;
    auto nodePoint = [&](int flatNodeIndex) {
        return dg::Vec3d(mesh.x.data()[flatNodeIndex], mesh.y.data()[flatNodeIndex], zAt(mesh, flatNodeIndex));
    };
    for (int k = 0; k < mesh.K; ++k) {
        for (int f = 0; f < Nfaces; ++f) {
            const int neighbour = mesh.EToE(k, f);
            if (neighbour < 0 || neighbour >= mesh.K) return -1;
            if (neighbour != k && mesh.EToE(neighbour, mesh.EToF(k, f)) != k) return -1;
        }
        if (!(mesh.J(0, k) > 0.0)) return -1;

        dg::Vec3d centroid = dg::Vec3d::Zero();
        for (int i = 0; i < Np; ++i) centroid += nodePoint(k * Np + i);
        centroid /= Np;

        for (int n = 0; n < totalFaceNodes; ++n) {
            const int surfaceIndex = k * totalFaceNodes + n;
            const dg::Vec3d pointM = nodePoint(mesh.vmapM(surfaceIndex));
            const dg::Vec3d pointP = nodePoint(mesh.vmapP(surfaceIndex));
            if ((pointM - pointP).norm() > 1e-8) return -1;
            const dg::Vec3d normal(mesh.nx(n, k), mesh.ny(n, k), normalZ(mesh, n, k));
            if (std::abs(normal.norm() - 1.0) > 1e-8) return -1;
            if (normal.dot(pointM - centroid) <= 0.0) ++inwardNormals;
            if (!(mesh.Fscale(n, k) > 0.0)) return -1;
        }
    }
    return inwardNormals;
}

} // namespace

class TestDG : public QObject {
    Q_OBJECT
private slots:
    // Dr/Ds(/Dt) must differentiate any polynomial of degree <= N exactly.
    void testDGBasis2DDerivatives() {
        for (int N : {3, 4}) {
            auto B = dg::buildBasis2D(N);
            dg::VecXd f = B.r.array().square() * B.s.array() + B.s.array().cube();
            dg::VecXd fr = 2.0 * B.r.array() * B.s.array();
            dg::VecXd fs = B.r.array().square() + 3.0 * B.s.array().square();
            QVERIFY2((B.Dr * f - fr).cwiseAbs().maxCoeff() < 1e-8, qPrintable(QString("Dr N=%1").arg(N)));
            QVERIFY2((B.Ds * f - fs).cwiseAbs().maxCoeff() < 1e-8, qPrintable(QString("Ds N=%1").arg(N)));
        }
    }

    void testDGBasis3DDerivatives() {
        for (int N : {3, 4}) {
            auto B = dg::buildBasis3D(N);
            dg::VecXd f = B.r.array().square() * B.s.array() + B.t.array().cube() + B.s.array() * B.t.array();
            dg::VecXd fr = 2.0 * B.r.array() * B.s.array();
            dg::VecXd fs = B.r.array().square() + B.t.array();
            dg::VecXd ft = 3.0 * B.t.array().square() + B.s.array();
            QVERIFY2((B.Dr * f - fr).cwiseAbs().maxCoeff() < 1e-8, qPrintable(QString("Dr N=%1").arg(N)));
            QVERIFY2((B.Ds * f - fs).cwiseAbs().maxCoeff() < 1e-8, qPrintable(QString("Ds N=%1").arg(N)));
            QVERIFY2((B.Dt * f - ft).cwiseAbs().maxCoeff() < 1e-8, qPrintable(QString("Dt N=%1").arg(N)));
        }
    }
    // A short DG run in a square room must stay finite and actually carry the pulse.
    void testDG2DStaysFinite() {
        dg::RoomPolygon2D room;
        room.vertices = {{0, 0}, {2, 0}, {2, 2}, {0, 2}};
        room.edgeAbsorption.assign(4, 0.2);
        room.edgeScattering.assign(4, 0.1);

        dg::DGParams params;
        params.polynomialOrder = 2;
        params.maxFrequency = 300.0;
        params.simulationDuration = 0.008; // pulse peaks at ~4.2 ms

        auto basis = dg::buildBasis2D(params.polynomialOrder);
        auto mesh = dg::buildMesh2D(room, basis, 0.4);
        QVERIFY(mesh.K > 0);

        dg::DGAcoustics2D solver(basis, mesh, params);
        auto result = solver.solve(dg::Vec2d(0.6, 0.7), dg::Vec2d(1.4, 1.2));
        QVERIFY(!result.impulseResponse.empty());
        float peak = 0.0f;
        for (float v : result.impulseResponse) {
            QVERIFY(std::isfinite(v));
            peak = (std::max)(peak, std::abs(v));
        }
        QVERIFY(peak > 0.0f);
    }

    // Default settings in a 10x10x3 m room would need ~100+ GB; the solver must refuse before meshing.
    void testDGRefusesOversizedRun() {
        dg::DGParams params;
        params.method = dg::DGMethod::DG_3D;
        params.polynomialOrder = 3;
        params.maxFrequency = 1000.0;
        std::vector<Vec3f> verts = {Vec3f(0, 0, 0), Vec3f(10, 10, 3)};

        dg::DGSolver solver;
        Bvh bvh;
        QElapsedTimer timer;
        timer.start();
        auto result = solver.solve(Vec3f(2, 2, 1), Vec3f(8, 8, 1), {}, verts, bvh, params);
        QVERIFY(result.impulseResponse.empty());
        QVERIFY(result.error.contains("too large"));
        QVERIFY(timer.elapsed() < 1000);
    }

    void testAbsorptionToImpedance() {
        const double rhoC = dg::AIR_DENSITY * dg::SOUND_SPEED;
        // alpha = 0.75 -> sqrt(1 - alpha) = 0.5 -> Z = rho c * 1.5 / 0.5
        QVERIFY(std::abs(dg::absorptionToImpedance(0.75) - 3.0 * rhoC) < 1e-9);
        double previous = std::numeric_limits<double>::max();
        for (double alpha = 0.0; alpha <= 1.0; alpha += 0.05) {
            const double impedance = dg::absorptionToImpedance(alpha);
            QVERIFY(std::isfinite(impedance) && impedance > rhoC);
            QVERIFY(impedance <= previous);
            previous = impedance;
        }
        // Out-of-range input is clamped, not NaN
        QCOMPARE(dg::absorptionToImpedance(-1.0), dg::absorptionToImpedance(0.0));
        QCOMPARE(dg::absorptionToImpedance(2.0), dg::absorptionToImpedance(1.0));
    }

    void testExtractRoomPolygonFromBoxSlice() {
        auto walls = boxWallInfos(0.3f);
        walls[4].absorption.fill(0.9f); // the x = 0 wall
        auto polygon = dg::extractRoomPolygon(walls, boxModelVertices(5, 4, 3), 1.5f);
        QVERIFY(polygon.vertices.size() >= 4);
        QCOMPARE(polygon.edgeAbsorption.size(), polygon.vertices.size());
        QCOMPARE(polygon.edgeScattering.size(), polygon.vertices.size());
        QVERIFY(std::abs(polygonArea(polygon.vertices) - 20.0) < 1e-4);
        for (const auto& vertex : polygon.vertices) {
            const bool onBoundary = std::abs(vertex.x()) < 1e-5 || std::abs(vertex.x() - 5) < 1e-5 ||
                                    std::abs(vertex.y()) < 1e-5 || std::abs(vertex.y() - 4) < 1e-5;
            QVERIFY(onBoundary);
        }
        // Edge i runs from vertex i to vertex i + 1 and must carry the absorption of the wall it lies on
        int edgesWithWrongAbsorption = 0;
        for (size_t i = 0; i < polygon.vertices.size(); ++i) {
            const dg::Vec2d midpoint = (polygon.vertices[i] + polygon.vertices[(i + 1) % polygon.vertices.size()]) / 2.0;
            const double expected = std::abs(midpoint.x()) < 1e-5 ? 0.9 : 0.3;
            if (std::abs(polygon.edgeAbsorption[i] - expected) > 1e-6) ++edgesWithWrongAbsorption;
        }
        QEXPECT_FAIL("", "BUG: closing the polygon pops one absorption too many, so the last edge gets the 0.2 default", Continue);
        QCOMPARE(edgesWithWrongAbsorption, 0);
    }

    void testExtractRoomPolygonOutsideRoomFallsBack() {
        auto polygon = dg::extractRoomPolygon(boxWallInfos(), boxModelVertices(5, 4, 3), 10.0f);
        QCOMPARE(static_cast<int>(polygon.vertices.size()), 4);
        QVERIFY(std::abs(polygonArea(polygon.vertices) - 5.02 * 4.02) < 1e-6); // bounding box + 1 cm margin
    }

    // Element areas (J x reference area 2) sum to the room area; connectivity is consistent.
    void testBuildMesh2DCoversRoom() {
        for (int N : {1, 3}) {
            auto basis = dg::buildBasis2D(N);
            auto mesh = dg::buildMesh2D(squareRoom(2.0), basis, 0.35);
            QVERIFY(mesh.K > 10);
            QCOMPARE(static_cast<int>(mesh.EToV.rows()), mesh.K);
            double area = 0.0;
            for (int k = 0; k < mesh.K; ++k) area += 2.0 * mesh.J(0, k);
            QVERIFY2(std::abs(area - 4.0) < 1e-6, qPrintable(QString("N=%1 area %2").arg(N).arg(area)));
            QCOMPARE(verifyMeshConnectivity(mesh, basis.Np, basis.Nfp, basis.Nfaces), 0);

            // Boundary nodes carry the wall impedance, interior nodes none
            const double wallImpedance = dg::absorptionToImpedance(0.2);
            int boundaryNodes = 0;
            for (int i = 0; i < mesh.boundaryImpedance.size(); ++i) {
                if (mesh.boundaryImpedance(i) == 0.0) continue;
                QVERIFY(std::abs(mesh.boundaryImpedance(i) - wallImpedance) < 1e-6 * wallImpedance);
                ++boundaryNodes;
            }
            QVERIFY(boundaryNodes > 0);
        }
    }

    // Tet volumes (J x reference volume 4/3) fill the box minus the 0.1 h inward margin.
    void testBuildMesh3DCoversRoom() {
        const float sizeX = 1.2f, sizeY = 1.0f, sizeZ = 0.8f;
        const double h = 0.3;
        auto walls = createBoxWalls(sizeX, sizeY, sizeZ);
        Bvh bvh;
        bvh.build(walls);
        auto basis = dg::buildBasis3D(2);
        auto mesh = dg::buildMesh3D(boxWallInfos(), boxModelVertices(sizeX, sizeY, sizeZ), bvh, basis, h);
        QVERIFY(mesh.K > 0);
        QCOMPARE(mesh.K % 6, 0); // whole cubes, 6 tets each
        double volume = 0.0;
        for (int k = 0; k < mesh.K; ++k) volume += 4.0 / 3.0 * mesh.J(0, k);
        const double margin = 0.2 * h;
        const double expected = (sizeX - margin) * (sizeY - margin) * (sizeZ - margin);
        QVERIFY2(std::abs(volume - expected) / expected < 1e-6, qPrintable(QString("%1 vs %2").arg(volume).arg(expected)));
        const int inwardNormals = verifyMeshConnectivity(mesh, basis.Np, basis.Nfp, basis.Nfaces);
        QVERIFY(inwardNormals >= 0);
        QEXPECT_FAIL("", "BUG: wrong sign of sx in DGMesh3D breaks the s=-1 and r+s+t=-1 face normals", Continue);
        QCOMPARE(inwardNormals, 0);
        QVERIFY((mesh.boundaryImpedance.array() > 0.0).any());
    }

    // [rx ry rz; sx sy sz; tx ty tz] must be the inverse of [xr xs xt; yr ys yt; zr zs zt] at every node.
    void testMesh3DGeometricFactorsInvertJacobian() {
        auto walls = createBoxWalls(1.0f, 0.9f, 0.7f);
        Bvh bvh;
        bvh.build(walls);
        auto basis = dg::buildBasis3D(2);
        auto mesh = dg::buildMesh3D(boxWallInfos(), boxModelVertices(1.0f, 0.9f, 0.7f), bvh, basis, 0.3);
        const dg::MatXd xr = basis.Dr * mesh.x, xs = basis.Ds * mesh.x, xt = basis.Dt * mesh.x;
        const dg::MatXd yr = basis.Dr * mesh.y, ys = basis.Ds * mesh.y, yt = basis.Dt * mesh.y;
        const dg::MatXd zr = basis.Dr * mesh.z, zs = basis.Ds * mesh.z, zt = basis.Dt * mesh.z;
        double worstError = 0.0;
        for (int k = 0; k < mesh.K; ++k)
            for (int i = 0; i < basis.Np; ++i) {
                Eigen::Matrix3d forward, inverse;
                forward << xr(i, k), xs(i, k), xt(i, k), yr(i, k), ys(i, k), yt(i, k), zr(i, k), zs(i, k), zt(i, k);
                inverse << mesh.rx(i, k), mesh.ry(i, k), mesh.rz(i, k), mesh.sx(i, k), mesh.sy(i, k), mesh.sz(i, k),
                           mesh.tx(i, k), mesh.ty(i, k), mesh.tz(i, k);
                worstError = (std::max)(worstError, (inverse * forward - Eigen::Matrix3d::Identity()).cwiseAbs().maxCoeff());
                QVERIFY(std::abs(mesh.J(i, k) - forward.determinant()) < 1e-12);
            }
        QEXPECT_FAIL("", "BUG: DGMesh3D computes sx = zt*yr - yt*zr; the cofactor is yt*zr - yr*zt", Continue);
        QVERIFY2(worstError < 1e-9, qPrintable(QString("max |inverse * forward - I| = %1").arg(worstError)));
    }

    void testFindElementAndTimeStep2D() {
        dg::DGParams params;
        params.polynomialOrder = 2;
        auto basis = dg::buildBasis2D(2);
        auto coarse = dg::buildMesh2D(squareRoom(2.0), basis, 0.5);
        auto fine = dg::buildMesh2D(squareRoom(2.0), basis, 0.25);
        dg::DGAcoustics2D coarseSolver(basis, coarse, params), fineSolver(basis, fine, params);

        // The element found for a point contains it (barycentric test on its vertices)
        for (const dg::Vec2d& point : {dg::Vec2d(0.3, 0.4), dg::Vec2d(1.0, 1.0), dg::Vec2d(1.7, 0.2)}) {
            const int k = fineSolver.findElement(point);
            QVERIFY(k >= 0 && k < fine.K);
            const dg::Vec2d a(fine.VX(fine.EToV(k, 0)), fine.VY(fine.EToV(k, 0)));
            const dg::Vec2d b(fine.VX(fine.EToV(k, 1)), fine.VY(fine.EToV(k, 1)));
            const dg::Vec2d c(fine.VX(fine.EToV(k, 2)), fine.VY(fine.EToV(k, 2)));
            auto cross = [](const dg::Vec2d& u, const dg::Vec2d& v) { return u.x() * v.y() - u.y() * v.x(); };
            const double d1 = cross(b - a, point - a), d2 = cross(c - b, point - b), d3 = cross(a - c, point - c);
            const bool inside = (d1 >= -1e-9 && d2 >= -1e-9 && d3 >= -1e-9) || (d1 <= 1e-9 && d2 <= 1e-9 && d3 <= 1e-9);
            QVERIFY2(inside, qPrintable(QString("point (%1, %2) not in element %3").arg(point.x()).arg(point.y()).arg(k)));
        }

        const double coarseDt = coarseSolver.computeTimeStep(), fineDt = fineSolver.computeTimeStep();
        QVERIFY(coarseDt > 0.0 && fineDt > 0.0);

        // Element quality (inradius / longest edge; equilateral = 0.289). The CFL step follows the worst element,
        // so one sliver makes every run proportionally slower.
        auto worstQuality = [](const dg::Mesh2D& mesh) {
            double worst = 1.0;
            for (int k = 0; k < mesh.K; ++k) {
                const dg::Vec2d a(mesh.VX(mesh.EToV(k, 0)), mesh.VY(mesh.EToV(k, 0)));
                const dg::Vec2d b(mesh.VX(mesh.EToV(k, 1)), mesh.VY(mesh.EToV(k, 1)));
                const dg::Vec2d c(mesh.VX(mesh.EToV(k, 2)), mesh.VY(mesh.EToV(k, 2)));
                const double area = std::abs((b - a).x() * (c - a).y() - (b - a).y() * (c - a).x()) / 2.0;
                const double perimeter = (b - a).norm() + (c - b).norm() + (a - c).norm();
                const double longest = (std::max)({(b - a).norm(), (c - b).norm(), (a - c).norm()});
                worst = (std::min)(worst, (2.0 * area / perimeter) / longest);
            }
            return worst;
        };
        QVERIFY(worstQuality(fine) > 0.1);
        QEXPECT_FAIL("", "BUG: buildMesh2D leaves sliver triangles near the boundary (quality 0.018 at h=0.5), shrinking dt ~5x", Continue);
        QVERIFY2(worstQuality(coarse) > 0.1, qPrintable(QString::number(worstQuality(coarse))));
        QEXPECT_FAIL("", "BUG: see sliver triangles above; the coarser mesh gets the smaller time step", Continue);
        QVERIFY2(coarseDt > fineDt, qPrintable(QString("coarse %1 fine %2").arg(coarseDt).arg(fineDt)));
        // Higher order means smaller steps: dt ~ 1 / (N + 1)^2
        auto basis4 = dg::buildBasis2D(4);
        params.polynomialOrder = 4;
        dg::DGAcoustics2D highOrder(basis4, dg::buildMesh2D(squareRoom(2.0), basis4, 0.5), params);
        QVERIFY(highOrder.computeTimeStep() < coarseDt);
    }

    // The Gaussian pulse (t0 = 4 sigma) must reach the listener after distance / c in 2D.
    void testDG2DArrivalTime() {
        dg::DGParams params;
        params.polynomialOrder = 3;
        params.maxFrequency = 500.0;
        params.simulationDuration = 0.012;
        auto basis = dg::buildBasis2D(3);
        auto mesh = dg::buildMesh2D(squareRoom(4.0), basis, 0.2);
        dg::DGAcoustics2D solver(basis, mesh, params);
        const dg::Vec2d source(1.0, 2.0), listener(2.5, 2.0);
        auto result = solver.solve(source, listener);
        QCOMPARE(static_cast<int>(result.impulseResponse.size()), result.numTimeSteps);
        QVERIFY(std::abs(result.duration - result.numTimeSteps / result.sampleRate) < 1e-12);

        const double sigma = 1.0 / (M_PI * params.maxFrequency);
        const double expectedArrival = 4.0 * sigma + (listener - source).norm() / dg::SOUND_SPEED;
        // Nearest wall reflection arrives >= 1.5 ms after the direct sound; search before it
        const int peak = peakIndex(result.impulseResponse, static_cast<size_t>((expectedArrival + 1e-3) * result.sampleRate));
        const double peakTime = peak / result.sampleRate;
        QVERIFY2(std::abs(peakTime - expectedArrival) < 1e-3,
                 qPrintable(QString("peak %1 ms, expected %2 ms").arg(peakTime * 1e3).arg(expectedArrival * 1e3)));
        for (float v : result.impulseResponse) QVERIFY(std::isfinite(v));
    }

    void testDG3DArrivalTime() {
        const float sizeX = 1.6f, sizeY = 1.2f, sizeZ = 1.0f;
        auto walls = createBoxWalls(sizeX, sizeY, sizeZ);
        Bvh bvh;
        bvh.build(walls);
        dg::DGParams params;
        params.method = dg::DGMethod::DG_3D;
        params.polynomialOrder = 2;
        params.maxFrequency = 400.0;
        params.simulationDuration = 0.009;
        auto basis = dg::buildBasis3D(2);
        auto mesh = dg::buildMesh3D(boxWallInfos(), boxModelVertices(sizeX, sizeY, sizeZ), bvh, basis, 0.14);
        dg::DGAcoustics3D solver(basis, mesh, params);
        const dg::Vec3d source(0.5, 0.6, 0.5), listener(1.1, 0.6, 0.5);

        std::vector<int> progressValues;
        auto result = solver.solve(source, listener, [&](int pct, const std::string&) { progressValues.push_back(pct); });
        QVERIFY(!result.impulseResponse.empty());
        float largest = 0.0f;
        for (float v : result.impulseResponse) {
            QVERIFY(std::isfinite(v));
            largest = (std::max)(largest, std::abs(v));
        }
        QEXPECT_FAIL("", "BUG: 3D source weights use exp(-d^2 / (0.02 J)) with J a volume scale (~3e-4), so they all underflow and the IR is silent", Continue);
        QVERIFY(largest > 0.0f);
        QVERIFY(!progressValues.empty());
        QCOMPARE(progressValues.back(), 100);
        QVERIFY(std::is_sorted(progressValues.begin(), progressValues.end()));

        const double sigma = 1.0 / (M_PI * params.maxFrequency);
        const double expectedArrival = 4.0 * sigma + (listener - source).norm() / dg::SOUND_SPEED;
        const int peak = peakIndex(result.impulseResponse, static_cast<size_t>((expectedArrival + 1e-3) * result.sampleRate));
        const double peakTime = peak / result.sampleRate;
        QEXPECT_FAIL("", "BUG: silent 3D IR (see source weights above)", Continue);
        QVERIFY2(std::abs(peakTime - expectedArrival) < 1e-3,
                 qPrintable(QString("peak %1 ms, expected %2 ms").arg(peakTime * 1e3).arg(expectedArrival * 1e3)));
    }

    void testDGCancelStopsTimeStepping() {
        dg::DGParams params;
        params.polynomialOrder = 2;
        params.maxFrequency = 300.0;
        params.simulationDuration = 0.02;
        auto basis = dg::buildBasis2D(2);
        auto mesh = dg::buildMesh2D(squareRoom(2.0), basis, 0.4);
        dg::DGAcoustics2D solver(basis, mesh, params);
        int calls = 0;
        auto result = solver.solve(dg::Vec2d(0.5, 0.5), dg::Vec2d(1.5, 1.5), nullptr, [&] { return ++calls > 50; });
        QCOMPARE(calls, 51);
        // Steps after the cancel are never computed and stay zero
        for (size_t i = 50; i < result.impulseResponse.size(); ++i) QCOMPARE(result.impulseResponse[i], 0.0f);
    }

    // DGSolver resamples to 44.1 kHz, peak-normalises and gives identical results from its mesh cache.
    void testDGSolverEndToEnd_data() {
        QTest::addColumn<int>("method");
        QTest::newRow("2D") << int(dg::DGMethod::DG_2D);
        QTest::newRow("3D") << int(dg::DGMethod::DG_3D);
    }

    void testDGSolverEndToEnd() {
        QFETCH(int, method);
        const float sizeX = 1.4f, sizeY = 1.1f, sizeZ = 0.9f;
        auto walls = createBoxWalls(sizeX, sizeY, sizeZ);
        Bvh bvh;
        bvh.build(walls);
        dg::DGParams params;
        params.method = static_cast<dg::DGMethod>(method);
        params.polynomialOrder = 2;
        params.maxFrequency = 250.0;
        params.simulationDuration = 0.01;

        dg::DGSolver solver;
        std::vector<int> progressValues;
        auto progress = [&](int pct, const QString&) { progressValues.push_back(pct); };
        const Vec3f source(0.4f, 0.5f, 0.45f), listener(1.0f, 0.6f, 0.45f);
        auto first = solver.solve(source, listener, boxWallInfos(), boxModelVertices(sizeX, sizeY, sizeZ), bvh, params, progress);
        QVERIFY(first.error.isEmpty());
        QCOMPARE(first.sampleRate, float(DEFAULT_SAMPLE_RATE));
        QVERIFY(std::abs(first.duration - 0.01f) < 1e-3f);
        QVERIFY(std::abs(int(first.impulseResponse.size()) - int(first.duration * DEFAULT_SAMPLE_RATE)) <= 2);
        float peak = 0.0f;
        for (float v : first.impulseResponse) peak = (std::max)(peak, std::abs(v));
        QEXPECT_FAIL("3D", "BUG: silent 3D IR cannot be peak-normalised (see testDG3DArrivalTime)", Continue);
        QVERIFY(std::abs(peak - 1.0f) < 1e-6f);
        QCOMPARE(progressValues.front(), 0);
        QCOMPARE(progressValues.back(), 100);
        QVERIFY(std::is_sorted(progressValues.begin(), progressValues.end()));

        auto second = solver.solve(source, listener, boxWallInfos(), boxModelVertices(sizeX, sizeY, sizeZ), bvh, params);
        QCOMPARE(second.impulseResponse, first.impulseResponse);

        // A changed order invalidates the cache instead of reusing the old basis
        params.polynomialOrder = 1;
        auto lowOrder = solver.solve(source, listener, boxWallInfos(), boxModelVertices(sizeX, sizeY, sizeZ), bvh, params);
        QVERIFY(!lowOrder.impulseResponse.empty());
        QEXPECT_FAIL("3D", "BUG: both 3D IRs are silent, so they compare equal", Continue);
        QVERIFY(lowOrder.impulseResponse != first.impulseResponse);
    }

    void testDGSolverCancelBeforeMeshing() {
        dg::DGParams params;
        params.polynomialOrder = 2;
        params.maxFrequency = 250.0;
        dg::DGSolver solver;
        Bvh bvh;
        auto result = solver.solve(Vec3f(0.5f, 0.5f, 0.5f), Vec3f(1, 1, 0.5f), boxWallInfos(), boxModelVertices(2, 2, 1),
                                   bvh, params, nullptr, [] { return true; });
        QVERIFY(result.impulseResponse.empty());
        QVERIFY(result.error.isEmpty());
    }

    void testGpuComputeStub() {
#if SEICHE_ENABLE_GL_COMPUTE
        QSKIP("GL compute backend is built in; the stub is not compiled");
#else
        dg::DGGpuCompute gpu;
        QVERIFY(!gpu.initContext());
        QVERIFY(!gpu.isAvailable());
        QVERIFY(QString::fromStdString(gpu.lastError()).contains("disabled"));
        QVERIFY(!gpu.init2D(dg::buildBasis2D(1), dg::Mesh2D{}));
        QCOMPARE(gpu.readImpulseResponse(5), std::vector<float>(5, 0.0f));
#endif
    }

};

QTEST_MAIN(TestDG)
#include "test_dg.moc"
