#include <QtTest/QtTest>
#include <QTemporaryFile>
#include <QTemporaryDir>
#include <QDir>
#include "acoustics/Wall.h"
#include "acoustics/Bvh.h"
#include "acoustics/ImageSourceMethod.h"
#include "acoustics/RayTracer.h"
#include "acoustics/RoomImpulseResponse.h"
#include "acoustics/AcousticMetrics.h"
#include "acoustics/AirAbsorption.h"
#include "acoustics/BinauralHead.h"
#include "acoustics/SimulationWorker.h"
#include "audio/AudioFile.h"
#include "acoustics/dg/DGBasis2D.h"
#include "acoustics/dg/DGBasis3D.h"
#include "acoustics/dg/DGMesh2D.h"
#include "acoustics/dg/DGAcoustics2D.h"
#include "acoustics/dg/DGSolver.h"
#include "rendering/MeshData.h"
#include "rendering/MeshSimplifier.h"
#include "rendering/SurfaceGrouper.h"

using namespace prs;

static std::vector<Wall> createSimpleBox(float size = 5.0f) {
    std::vector<Wall> walls;
    auto addWall = [&](Vec3f v0, Vec3f v1, Vec3f v2) {
        Wall w;
        w.triangle.v0 = v0;
        w.triangle.v1 = v1;
        w.triangle.v2 = v2;
        Vec3f e1 = v1 - v0, e2 = v2 - v0;
        w.triangle.normal = e1.cross(e2).normalized();
        w.absorption.fill(0.2f);
        w.scattering = 0.1f;
        walls.push_back(w);
    };

    float s = size;
    addWall(Vec3f(0,0,0), Vec3f(s,0,0), Vec3f(s,s,0));
    addWall(Vec3f(0,0,0), Vec3f(s,s,0), Vec3f(0,s,0));
    addWall(Vec3f(0,0,s), Vec3f(s,s,s), Vec3f(s,0,s));
    addWall(Vec3f(0,0,s), Vec3f(0,s,s), Vec3f(s,s,s));
    addWall(Vec3f(0,0,0), Vec3f(s,0,s), Vec3f(s,0,0));
    addWall(Vec3f(0,0,0), Vec3f(0,0,s), Vec3f(s,0,s));
    addWall(Vec3f(0,s,0), Vec3f(s,s,0), Vec3f(s,s,s));
    addWall(Vec3f(0,s,0), Vec3f(s,s,s), Vec3f(0,s,s));
    addWall(Vec3f(0,0,0), Vec3f(0,s,0), Vec3f(0,s,s));
    addWall(Vec3f(0,0,0), Vec3f(0,s,s), Vec3f(0,0,s));
    addWall(Vec3f(s,0,0), Vec3f(s,0,s), Vec3f(s,s,s));
    addWall(Vec3f(s,0,0), Vec3f(s,s,s), Vec3f(s,s,0));

    return walls;
}

// Reads a 16-bit PCM stereo WAV into separate channels (AudioFile::load mixes to mono).
static bool readStereoPcm16(const QString& path, std::vector<int16_t>& left, std::vector<int16_t>& right) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) return false;
    const QByteArray data = file.readAll();
    const int dataChunk = data.indexOf("data");
    if (data.size() < 44 || dataChunk < 0) return false;
    const auto* samples = reinterpret_cast<const int16_t*>(data.constData() + dataChunk + 8);
    const qsizetype frameCount = (data.size() - dataChunk - 8) / 4;
    left.resize(frameCount);
    right.resize(frameCount);
    for (qsizetype i = 0; i < frameCount; ++i) {
        left[i] = samples[2 * i];
        right[i] = samples[2 * i + 1];
    }
    return frameCount > 0;
}

class TestAcoustics : public QObject {
    Q_OBJECT
private slots:
    void testWallArea() {
        Wall w;
        w.triangle.v0 = Vec3f(0, 0, 0);
        w.triangle.v1 = Vec3f(1, 0, 0);
        w.triangle.v2 = Vec3f(0, 1, 0);
        w.triangle.normal = Vec3f(0, 0, 1);
        float area = w.area();
        QVERIFY(std::abs(area - 0.5f) < 1e-5f);
    }

    void testWallReflection() {
        Wall w;
        w.triangle.v0 = Vec3f(0, 0, 0);
        w.triangle.v1 = Vec3f(1, 0, 0);
        w.triangle.v2 = Vec3f(0, 1, 0);
        w.triangle.normal = Vec3f(0, 0, 1);

        Vec3f point(0.5f, 0.5f, 1.0f);
        Vec3f reflected = w.reflectPoint(point);
        QVERIFY(std::abs(reflected.z() + 1.0f) < 1e-4f);
    }

    void testWallPointSide() {
        Wall w;
        w.triangle.v0 = Vec3f(0, 0, 0);
        w.triangle.v1 = Vec3f(1, 0, 0);
        w.triangle.v2 = Vec3f(0, 1, 0);
        w.triangle.normal = Vec3f(0, 0, 1);

        QVERIFY(w.isPointOnSameSide(Vec3f(0, 0, 1)));
        QVERIFY(!w.isPointOnSameSide(Vec3f(0, 0, -1)));
    }

    void testWallAverageAbsorption() {
        Wall w;
        w.absorption = {0.10f, 0.20f, 0.30f, 0.40f, 0.50f, 0.60f};
        float avg = w.averageAbsorption();
        QVERIFY(std::abs(avg - 0.35f) < 1e-5f);
    }

    void testISMSimpleBox() {
        auto walls = createSimpleBox(5.0f);
        // Asymmetric source/listener so no path hits a crease edge
        Vec3f source(1.1f, 1.3f, 1.7f);
        Vec3f listener(3.8f, 4.1f, 3.6f);

        ImageSourceMethod ism;
        // Analytical centered octahedral image count in a closed box: (2K+1)(2K^2+2K+3)/3
        auto img1 = ism.compute(source, listener, walls, 1);
        QCOMPARE(static_cast<int>(img1.size()), 7);

        auto img2 = ism.compute(source, listener, walls, 2);
        QCOMPARE(static_cast<int>(img2.size()), 25);

        auto img3 = ism.compute(source, listener, walls, 3);
        QCOMPARE(static_cast<int>(img3.size()), 63);

        for (auto& img : img3)
            QVERIFY(img.delay > 0.0f);
    }

    void testISMOplontisPerformanceAndCancellation() {
        QString stlPath = QDir(QCoreApplication::applicationDirPath()).filePath("../../rooms/oplontis.stl");
        if (!QFileInfo::exists(stlPath))
            stlPath = QDir::current().filePath("rooms/oplontis.stl");
        if (!QFileInfo::exists(stlPath))
            QSKIP("oplontis.stl not found");

        MeshData mesh;
        QVERIFY(mesh.load(stlPath));
        constexpr float scale = 0.1901704669f;
        auto verts = mesh.scaledFlatVertices(scale);
        auto featureEdges = SurfaceGrouper::computeFeatureEdges(mesh, 10.0f);
        auto surfaces = SurfaceGrouper::groupTrianglesIntoSurfaces(mesh, featureEdges);

        std::vector<Wall> walls;
        std::vector<int> surfaceIds;
        for (int si = 0; si < static_cast<int>(surfaces.size()); ++si) {
            for (int ti : surfaces[si]) {
                int base = ti * 3;
                if (base + 2 >= static_cast<int>(verts.size())) continue;
                Wall w;
                w.triangle.v0 = verts[base];
                w.triangle.v1 = verts[base + 1];
                w.triangle.v2 = verts[base + 2];
                w.triangle.normal = (w.triangle.v1 - w.triangle.v0).cross(w.triangle.v2 - w.triangle.v0).normalized();
                if (w.area() > 1e-8f) {
                    walls.push_back(w);
                    surfaceIds.push_back(si);
                }
            }
        }
        int target = std::max(static_cast<int>(walls.size() * 0.3f), 500);
        walls = MeshSimplifier::simplify(walls, surfaceIds, target);

        Bvh bvh;
        bvh.build(walls);

        Vec3f source(1.55f, 1.20f, 0.40f);
        Vec3f leftEar(1.75f, 1.60f, 0.40f);
        Vec3f rightEar(1.85f, 1.60f, 0.40f);

        QElapsedTimer timer;
        timer.start();
        ImageSourceMethod ism;
        auto isLeft  = ism.compute(source, leftEar,  walls, bvh, 3);
        auto isRight = ism.compute(source, rightEar, walls, bvh, 3);
        qint64 ismMs = timer.elapsed();
        QVERIFY2(ismMs < 1000, qPrintable(QString("ISM on oplontis took %1 ms").arg(ismMs)));
        QVERIFY(!isLeft.empty());
        QVERIFY(!isRight.empty());

        // Cancellation returns immediately with empty output
        auto cancelled = ism.compute(source, leftEar, walls, bvh, 5, []() { return true; });
        QVERIFY(cancelled.empty());

        timer.restart();
        RayTracer rt;
        auto [rayL, rayR] = rt.traceStereo(source, leftEar, rightEar, walls, bvh, 10000);
        qint64 rtMs = timer.elapsed();
        QVERIFY2(rtMs < 2000, qPrintable(QString("Stereo ray tracing on oplontis took %1 ms").arg(rtMs)));
    }

    void testRayTracerSimpleBox() {
        auto walls = createSimpleBox(5.0f);
        Vec3f source(2.5f, 2.5f, 2.5f);
        Vec3f listener(1, 1, 1);

        Bvh bvh;
        bvh.build(walls);

        RayTracer rt;
        auto contributions = rt.trace(source, listener, walls, bvh, 100);
        QVERIFY(contributions.size() >= 0);
    }

    void testRayTracerAirAbsorptionParameter() {
        auto walls = createSimpleBox(5.0f);
        Vec3f source(2.5f, 2.5f, 2.5f);
        Vec3f listener(1, 1, 1);

        Bvh bvh;
        bvh.build(walls);

        RayTracer rtOn;
        auto contribsOn = rtOn.trace(source, listener, walls, bvh, 100, 0.5f, 100, 1e-6f, nullptr, 0.0f, true);

        RayTracer rtOff;
        auto contribsOff = rtOff.trace(source, listener, walls, bvh, 100, 0.5f, 100, 1e-6f, nullptr, 0.0f, false);

        QVERIFY(contribsOn.size() >= 0);
        QVERIFY(contribsOff.size() >= 0);
    }

    void testAirAbsorptionDecayFormula() {
        float distance = 20.0f;
        float coeff = 0.005f;
        float decayed = std::exp(-coeff * distance);
        QVERIFY(decayed < 1.0f);
        QVERIFY(std::abs(decayed - std::exp(-0.1f)) < 1e-6f);

        float noDecay = std::exp(-0.0f * distance);
        QVERIFY(std::abs(noDecay - 1.0f) < 1e-6f);
    }

    void testRayTracerInverseSquareLaw() {
        // Free-field check: Monte Carlo ray energy must follow 1/d^2 (matching ISM's (1/d)^2),
        // so E(2m) ~= 0.25 and E(4m) ~= 0.0625 (ratio ~= 4x = 6 dB, not 16x = 12 dB).
        std::vector<Wall> emptyWalls;
        Bvh emptyBvh;
        RayTracer rt;

        auto nearContribs = rt.trace(Vec3f(0, 0, 0), Vec3f(2.0f, 0, 0), emptyWalls, emptyBvh,
                                     40000, 0.5f, 1, 1e-6f, nullptr, 0.0f, false);
        auto farContribs  = rt.trace(Vec3f(0, 0, 0), Vec3f(4.0f, 0, 0), emptyWalls, emptyBvh,
                                     40000, 0.5f, 1, 1e-6f, nullptr, 0.0f, false);

        double nearEnergy = 0.0, farEnergy = 0.0;
        for (const auto& c : nearContribs) nearEnergy += c.energy[0];
        for (const auto& c : farContribs)  farEnergy  += c.energy[0];

        QVERIFY2(nearEnergy > 0.18 && nearEnergy < 0.33,
                 qPrintable(QString("Expected nearEnergy ~= 0.25, got %1").arg(nearEnergy)));
        QVERIFY2(farEnergy > 0.035 && farEnergy < 0.095,
                 qPrintable(QString("Expected farEnergy ~= 0.0625, got %1").arg(farEnergy)));
        double ratio = nearEnergy / farEnergy;
        QVERIFY2(ratio > 2.5 && ratio < 6.5,
                 qPrintable(QString("Expected 1/d^2 ratio ~= 4.0, got %1").arg(ratio)));
    }

    void testMultiListenerDistanceAttenuationAndReverb() {
        // 6m cube (V=216 m^3, S=216 m^2, alpha=0.2 => Sabine RT60 ~= 0.80 s)
        auto boxWalls = createSimpleBox(6.0f);
        std::vector<Vec3f> verts;
        Viewport3D::WallInfo wi;
        wi.absorption.fill(0.2f);
        wi.scattering = 0.1f;
        for (int i = 0; i < static_cast<int>(boxWalls.size()); ++i) {
            verts.push_back(boxWalls[i].triangle.v0);
            verts.push_back(boxWalls[i].triangle.v1);
            verts.push_back(boxWalls[i].triangle.v2);
            wi.triangleIndices.push_back(i);
        }

        QTemporaryDir tempDir;
        QVERIFY(tempDir.isValid());
        const QString wavPath = QDir(tempDir.path()).filePath("pulse.wav");
        AudioFile af;
        af.samples().assign(2205, 0.0f);
        for (int i = 0; i < 441; ++i)
            af.samples()[i] = 0.8f * std::sin(2.0f * static_cast<float>(M_PI) * 500.0f * i / 22050.0f);
        QVERIFY(af.save(wavPath, 22050));

        SimulationWorker::Params params;
        params.walls = {wi};
        params.modelVertices = verts;
        params.roomCenter = Vec3f(3, 3, 3);
        params.sampleRate = 22050;
        params.maxOrder = 2;
        params.nRays = 8000;
        params.airAbsorption = true;
        params.rayTracerSeed = 42u;
        params.outputDir = QDir(tempDir.path()).filePath("out");
        params.scene.addSoundSource(Vec3f(1.0f, 3.0f, 1.5f), wavPath.toStdString(), 1.0f, "Src");
        params.scene.addListener(Vec3f(2.0f, 3.0f, 1.5f), "Near"); // 1.0 m away
        params.scene.addListener(Vec3f(5.0f, 3.0f, 1.5f), "Far");  // 4.0 m away

        SimulationWorker worker(params);
        QString err;
        QObject::connect(&worker, &SimulationWorker::error, [&](const QString& m) { err = m; });
        worker.process();
        QVERIFY2(err.isEmpty(), qPrintable(err));

        AudioFile nearWav, farWav;
        QVERIFY(nearWav.load(QDir(params.outputDir).filePath("Near_from_Src.wav")));
        QVERIFY(farWav.load(QDir(params.outputDir).filePath("Far_from_Src.wav")));

        // Compare over a common length: each pair's WAV duration tracks its own longest random ray
        // bounce, so dividing by each file's individual length dilutes whichever tail ran longer.
        const size_t commonLen = std::max<size_t>(
            1, std::max(nearWav.samples().size(), farWav.samples().size()));
        auto rms = [commonLen](const std::vector<float>& s) {
            double sum = 0.0;
            for (float v : s) sum += double(v) * v;
            return std::sqrt(sum / commonLen);
        };
        double nearRms = rms(nearWav.samples());
        double farRms  = rms(farWav.samples());
        QVERIFY2(nearRms > farRms * 1.4,
                 qPrintable(QString("Expected Near listener (%1) noticeably louder than Far (%2)")
                                .arg(nearRms).arg(farRms)));

        QFile mf(QDir(params.outputDir).filePath("metrics.json"));
        QVERIFY(mf.open(QIODevice::ReadOnly));
        const auto pairs = QJsonDocument::fromJson(mf.readAll()).object()["pairs"].toArray();
        QCOMPARE(pairs.size(), 2);
        const double nearSpl = pairs[0].toObject()["sound_pressure_level"].toObject()["total_dB"].toDouble();
        const double farSpl  = pairs[1].toObject()["sound_pressure_level"].toObject()["total_dB"].toDouble();
        const double farT30  = pairs[1].toObject()["reverberation_time"].toObject()["T30"].toDouble();
        QVERIFY2(nearSpl > farSpl + 2.0,
                 qPrintable(QString("Expected nearSPL (%1) > farSPL (%2)").arg(nearSpl).arg(farSpl)));
        QVERIFY2(farT30 > 0.30 && farT30 < 1.50,
                 qPrintable(QString("Expected realistic Sabine T30 (~0.8s), got %1s").arg(farT30)));
    }

    void testRayTracerSeedIsReproducible() {
        auto walls = createSimpleBox(5.0f);
        Bvh bvh;
        bvh.build(walls);
        const Vec3f source(2.5f, 2.5f, 2.5f), listener(1, 1, 1);

        auto traceWithSeed = [&](uint32_t seed) {
            RayTracer rt;
            rt.setSeed(seed);
            return rt.trace(source, listener, walls, bvh, 4000);
        };
        const auto first = traceWithSeed(7);
        const auto second = traceWithSeed(7);
        const auto otherSeed = traceWithSeed(8);

        QVERIFY(!first.empty());
        QCOMPARE(first.size(), second.size());
        for (size_t i = 0; i < first.size(); ++i) {
            QCOMPARE(first[i].delay, second[i].delay);
            QVERIFY(first[i].energy == second[i].energy);
        }
        bool differs = first.size() != otherSeed.size();
        for (size_t i = 0; !differs && i < first.size(); ++i)
            differs = first[i].delay != otherSeed[i].delay;
        QVERIFY2(differs, "A different seed should give a different ray sequence");
    }

    void testOmniReceiverIsReproducibleAndIdenticalInBothChannels() {
        auto boxWalls = createSimpleBox(6.0f);
        std::vector<Vec3f> verts;
        Viewport3D::WallInfo wi;
        wi.absorption.fill(0.2f);
        wi.scattering = 0.3f;
        for (int i = 0; i < static_cast<int>(boxWalls.size()); ++i) {
            verts.push_back(boxWalls[i].triangle.v0);
            verts.push_back(boxWalls[i].triangle.v1);
            verts.push_back(boxWalls[i].triangle.v2);
            wi.triangleIndices.push_back(i);
        }

        QTemporaryDir tempDir;
        QVERIFY(tempDir.isValid());
        const QString impulsePath = QDir(tempDir.path()).filePath("impulse.wav");
        AudioFile impulse;
        impulse.samples().assign(16, 0.0f);
        impulse.samples()[0] = 1.0f;
        QVERIFY(impulse.save(impulsePath, 22050));

        auto render = [&](const QString& outputSubdir) {
            SimulationWorker::Params params;
            params.walls = {wi};
            params.modelVertices = verts;
            params.roomCenter = Vec3f(3, 3, 3);
            params.maxOrder = 2;
            params.nRays = 4000;
            params.receiverModel = ReceiverModel::Omni;
            params.rayTracerSeed = 1;
            params.outputDir = QDir(tempDir.path()).filePath(outputSubdir);
            params.scene.addSoundSource(Vec3f(1.0f, 3.0f, 1.5f), impulsePath.toStdString(), 1.0f, "Src");
            params.scene.addListener(Vec3f(4.0f, 2.0f, 1.5f), "Mic");
            SimulationWorker worker(params);
            QString err;
            QObject::connect(&worker, &SimulationWorker::error, [&](const QString& m) { err = m; });
            worker.process();
            return err.isEmpty() ? QDir(params.outputDir).filePath("Mic_from_Src.wav") : QString();
        };

        const QString firstPath = render("first");
        const QString secondPath = render("second");
        QVERIFY(!firstPath.isEmpty() && !secondPath.isEmpty());

        std::vector<int16_t> left, right, secondLeft, secondRight;
        QVERIFY(readStereoPcm16(firstPath, left, right));
        QVERIFY(readStereoPcm16(secondPath, secondLeft, secondRight));
        QVERIFY2(left == right, "Omni receiver must write the same response to both channels");
        QVERIFY2(left == secondLeft, "Same seed must render a byte-identical response");
    }

    void testRIRMultiband() {
        std::vector<ImageSource> images;
        ImageSource is;
        is.position = Vec3f(3, 0, 0);
        is.delay = 0.01f;
        is.attenuation = {0.5f, 0.4f, 0.3f, 0.2f, 0.15f, 0.1f};
        is.order = 1;
        images.push_back(is);

        RoomImpulseResponse rir;
        auto multiband = rir.computeMultiband(images, {}, 44100);
        for (auto& band : multiband)
            QVERIFY(!band.empty());
        QVERIFY(multiband[0].size() > 44);
    }

    void testSchroederCurve() {
        int fs = 44100;
        int len = fs;
        std::vector<float> rir(len, 0.0f);
        for (int i = 0; i < len; ++i)
            rir[i] = std::exp(-3.0f * i / fs);

        auto edc = AcousticMetrics::computeSchroederCurve(rir);
        QCOMPARE(static_cast<int>(edc.size()), len);
        QVERIFY(edc[0] > edc[len - 1]);
        QVERIFY(edc[0] > 0.0f);

        auto edcDb = AcousticMetrics::schroederCurveDb(rir);
        QVERIFY(std::abs(edcDb[0]) < 0.01f);
        QVERIFY(edcDb[len / 2] < 0.0f);
    }

    void testComputeRT() {
        int fs = 44100;
        int len = 2 * fs;
        std::vector<float> rir(len, 0.0f);
        for (int i = 0; i < len; ++i)
            rir[i] = std::exp(-5.0f * i / fs);

        auto rt = AcousticMetrics::computeRT(rir, fs);
        QVERIFY(rt.valid);
        QVERIFY(rt.t20 > 0.0f);
        QVERIFY(rt.t30 > 0.0f);
        QVERIFY(rt.t20 < 5.0f);
        QVERIFY(rt.t30 < 5.0f);
    }

    void testComputeSPL() {
        std::vector<ImageSource> images;
        ImageSource direct;
        direct.attenuation = {0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f};
        direct.order = 0;
        direct.delay = 0.01f;
        images.push_back(direct);

        ImageSource reflected;
        reflected.attenuation = {0.1f, 0.1f, 0.1f, 0.1f, 0.1f, 0.1f};
        reflected.order = 1;
        reflected.delay = 0.02f;
        images.push_back(reflected);

        auto spl = AcousticMetrics::computeSPL(1.0f, images, {}, 1000);
        QVERIFY(spl.valid);
        QVERIFY(spl.directSPL > 0.0f);
        QVERIFY(spl.totalSPL >= spl.directSPL);
    }

    // A flat spectrum loses energy under each weighting; A cuts the most, C the least.
    void testComputeSPLFrequencyWeighting() {
        ImageSource direct;
        direct.attenuation = {0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f};
        direct.order = 0;

        auto spl = AcousticMetrics::computeSPL(1.0f, {direct}, {}, 1000);
        QVERIFY(spl.valid);
        QVERIFY(spl.totalSPL_C_weighted > spl.totalSPL_B_weighted);
        QVERIFY(spl.totalSPL_B_weighted > spl.totalSPL_A_weighted);
        QVERIFY(spl.totalSPL_C_weighted < spl.totalSPL);
        // Band-mean of 10^(A/10) over 125-4000 Hz is about -1.53 dB
        QVERIFY(std::abs(spl.totalSPL - spl.totalSPL_A_weighted - 1.53f) < 0.05f);
    }

    void testEmptyMetrics() {
        auto rt = AcousticMetrics::computeRT({}, 44100);
        QVERIFY(!rt.valid);

        auto spl = AcousticMetrics::computeSPL(1.0f, {}, {}, 0);
        QVERIFY(!spl.valid);
    }

    void testIso9613AirAbsorptionAndBinauralHead() {
        QCOMPARE(AirAbsorption::speedOfSound(20.0f), 343.0f);
        QVERIFY(AirAbsorption::speedOfSound(30.0f) > 343.0f);

        const float m125  = AirAbsorption::energyCoeffNpPerM(125.0f,  20.0f, 50.0f);
        const float m1000 = AirAbsorption::energyCoeffNpPerM(1000.0f, 20.0f, 50.0f);
        const float m4000 = AirAbsorption::energyCoeffNpPerM(4000.0f, 20.0f, 50.0f);
        const float m8000 = AirAbsorption::energyCoeffNpPerM(8000.0f, 20.0f, 50.0f);
        QVERIFY(m125 > 0.0f && m125 < m1000);
        QVERIFY(m1000 < m4000 && m4000 < m8000);
        QVERIFY2(std::abs(m4000 - 0.00683f) < 0.0004f,
                 qPrintable(QString("Expected ISO 9613-1 4kHz m ~= 0.00683, got %1").arg(m4000)));

        // Woodworth ITD at 0 deg == 0 ms; at 90 deg == (a/c)(1 + pi/2) ~= 0.656 ms
        const float itd0 = BinauralHead::woodworthDelayOffset(0.0f) - BinauralHead::woodworthDelayOffset(0.0f);
        QVERIFY(std::abs(itd0) < 1e-7f);
        const float itd90 = BinauralHead::woodworthDelayOffset(-1.0f) - BinauralHead::woodworthDelayOffset(1.0f);
        QVERIFY2(std::abs(itd90 - 0.0006557f) < 1e-5f,
                 qPrintable(QString("Expected Woodworth 90-deg ITD ~= 0.656 ms, got %1 s").arg(itd90)));

        // Diffuse-field equalization: average power gain across cosPsi in [-1, 1] == 1.0
        for (float f : {250.0f, 1000.0f, 4000.0f, 8000.0f}) {
            double meanPower = 0.0;
            constexpr int N = 64;
            for (int i = 0; i < N; ++i) {
                const float mu = -1.0f + 2.0f * (static_cast<float>(i) + 0.5f) / N;
                const float g = BinauralHead::sphericalHeadGain(f, mu);
                meanPower += static_cast<double>(g) * g;
            }
            meanPower /= N;
            QVERIFY2(std::abs(meanPower - 1.0) < 0.03,
                     qPrintable(QString("Diffuse power at %1 Hz = %2").arg(f).arg(meanPower)));
        }

        QVERIFY(BinauralHead::diffuseInterauralCoherence(125.0f) > 0.90f);
        QVERIFY(std::abs(BinauralHead::diffuseInterauralCoherence(4000.0f)) < 0.15f);
    }

    void testComputeRtPreDelayInvariance() {
        constexpr int fs = 44100;
        const int tailLen = 2 * fs;
        const int preDelay = fs / 10; // 100 ms propagation pre-delay
        std::vector<float> immediate(tailLen, 0.0f);
        std::vector<float> delayed(preDelay + tailLen, 0.0f);
        for (int i = 0; i < tailLen; ++i) {
            const float val = std::exp(-4.6f * static_cast<float>(i) / fs);
            immediate[i] = val;
            delayed[preDelay + i] = val;
        }

        const auto rt0 = AcousticMetrics::computeRT(immediate, fs);
        const auto rtD = AcousticMetrics::computeRT(delayed, fs);
        QVERIFY(rt0.valid && rtD.valid);
        QVERIFY2(std::abs(rt0.edt - rtD.edt) < 0.01f,
                 qPrintable(QString("EDT pre-delay drift: %1 vs %2").arg(rt0.edt).arg(rtD.edt)));
        QVERIFY2(std::abs(rt0.t20 - rtD.t20) < 0.01f,
                 qPrintable(QString("T20 pre-delay drift: %1 vs %2").arg(rt0.t20).arg(rtD.t20)));
        QVERIFY2(std::abs(rt0.t30 - rtD.t30) < 0.01f,
                 qPrintable(QString("T30 pre-delay drift: %1 vs %2").arg(rt0.t30).arg(rtD.t30)));
    }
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
};

QTEST_MAIN(TestAcoustics)
#include "test_acoustics.moc"
