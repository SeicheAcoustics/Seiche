#include <QtTest/QtTest>
#include "rendering/Camera.h"
#include "rendering/RayPicking.h"

using namespace prs;

class TestRendering : public QObject {
    Q_OBJECT
private slots:
    void testCameraDefaults() {
        Camera cam;
        QVERIFY(cam.distance() >= 0);
    }

    void testCameraOrbit() {
        Camera cam;
        cam.setDistance(5.0f);
        float initDist = cam.distance();
        cam.orbit(10, 20);
        QCOMPARE(cam.distance(), initDist);
    }

    void testCameraZoom() {
        Camera cam;
        cam.setDistance(5.0f);
        cam.setDistanceLimits(1.0f, 100.0f);
        float before = cam.distance();
        cam.zoom(1.0f, 10.0f);
        QVERIFY(cam.distance() != before);
    }

    void testCameraZoomPastMinimumMovesForward() {
        Camera cam;
        cam.setDistanceLimits(1.0f, 100.0f);
        cam.setDistance(1.0f);
        Vec3f eyeBefore = cam.eyePosition();
        Vec3f viewDir = (cam.target() - eyeBefore).normalized();

        cam.zoom(1.0f, 10.0f);  // one notch = 1 unit, all of it past the limit
        QCOMPARE(cam.distance(), 1.0f);
        Vec3f moved = cam.eyePosition() - eyeBefore;
        QVERIFY(std::abs(moved.norm() - 1.0f) < 1e-5f);
        QVERIFY(moved.normalized().dot(viewDir) > 0.9999f);

        // Toward a focus point, the camera moves along the eye -> focus ray
        Camera f;
        f.setDistanceLimits(1.0f, 100.0f);
        f.setDistance(1.0f);
        Vec3f eye0 = f.eyePosition();
        Vec3f focus(0.5f, 0.2f, -0.3f);
        f.zoom(1.0f, 10.0f, focus);
        Vec3f d = (f.eyePosition() - eye0).normalized();
        QVERIFY(d.dot((focus - eye0).normalized()) > 0.9999f);
    }

    void testCameraReset() {
        Camera cam;
        cam.setDistance(5.0f);
        cam.orbit(50, 50);
        cam.reset(10.0f);
        QVERIFY(cam.distance() > 0);
    }

    void testCameraPanMovesTargetAndEye() {
        Camera cam;
        cam.setDistance(5.0f);
        QVERIFY(cam.target().isZero());
        Vec3f eyeBefore = cam.eyePosition();

        cam.pan(1.0f, 2.0f);
        Vec3f moved = cam.target();
        QVERIFY(std::abs(moved.norm() - std::sqrt(5.0f)) < 1e-5f);
        QCOMPARE(moved.z(), 0.0f); // stays on the ground plane
        QVERIFY((cam.eyePosition() - eyeBefore - moved).norm() < 1e-5f);
        QCOMPARE(cam.distance(), 5.0f);

        // Forward points from the eye toward the target, flattened.
        Camera fwd;
        Vec3f toTarget = -fwd.eyePosition();
        toTarget.z() = 0;
        fwd.pan(0.0f, 1.0f);
        QVERIFY(fwd.target().dot(toTarget) > 0);

        cam.reset(10.0f);
        QVERIFY(cam.target().isZero());
    }

    void testRayTriangleHit() {
        Triangle tri;
        tri.v0 = Vec3f(0, 0, 0);
        tri.v1 = Vec3f(1, 0, 0);
        tri.v2 = Vec3f(0, 1, 0);
        tri.normal = Vec3f(0, 0, 1);

        Vec3f origin(0.2f, 0.2f, 1.0f);
        Vec3f dir(0, 0, -1);
        auto t = RayPicking::rayTriangleIntersect(origin, dir, tri);
        QVERIFY(t.has_value());
        QVERIFY(std::abs(*t - 1.0f) < 1e-4f);
    }

    void testRayTriangleMiss() {
        Triangle tri;
        tri.v0 = Vec3f(0, 0, 0);
        tri.v1 = Vec3f(1, 0, 0);
        tri.v2 = Vec3f(0, 1, 0);
        tri.normal = Vec3f(0, 0, 1);

        Vec3f origin(5, 5, 1);
        Vec3f dir(0, 0, -1);
        auto t = RayPicking::rayTriangleIntersect(origin, dir, tri);
        QVERIFY(!t.has_value());
    }

    void testRaySphereHit() {
        Vec3f origin(0, 0, 5);
        Vec3f dir(0, 0, -1);
        auto t = RayPicking::raySphereIntersect(origin, dir, Vec3f(0, 0, 0), 1.0f);
        QVERIFY(t.has_value());
        QVERIFY(*t > 3.5f && *t < 4.5f);
    }

    void testRaySphereMiss() {
        Vec3f origin(0, 0, 5);
        Vec3f dir(0, 0, -1);
        auto t = RayPicking::raySphereIntersect(origin, dir, Vec3f(10, 10, 0), 1.0f);
        QVERIFY(!t.has_value());
    }
};

QTEST_MAIN(TestRendering)
#include "test_rendering.moc"
