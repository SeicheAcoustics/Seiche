#include "SimulationWorker.h"
#include "AirAbsorption.h"
#include "BinauralHead.h"
#include "Wall.h"
#include "Bvh.h"
#include "ImageSourceMethod.h"
#include "RayTracer.h"
#include "RoomImpulseResponse.h"
#include "RenderExports.h"
#include "AcousticMetrics.h"
#include "dg/DGSolver.h"
#include "rendering/RayPicking.h"
#include "rendering/MeshSimplifier.h"
#include "audio/AudioFile.h"
#include "audio/SignalProcessing.h"

#include <QCoreApplication>
#include <QDir>
#include <QDateTime>
#include <QDebug>
#include <QElapsedTimer>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QFile>

#include <algorithm>
#include <cmath>
#include <map>
#include <random>
#include <set>

namespace {

QString sanitizeFilename(const QString& raw) {
    QString out;
    out.reserve(raw.size());
    for (QChar ch : raw) {
        if (ch.isLetterOrNumber() || ch == '.' || ch == '_' || ch == '-')
            out.append(ch);
        else
            out.append('_');
    }
    while (out.contains(".."))
        out.replace("..", "_");
    while (out.startsWith('.'))
        out.remove(0, 1);
    if (out.isEmpty())
        out = "unnamed";
    return out;
}

QString uniqueFilename(const QString& baseName, const QString& ext, std::set<QString>& used) {
    QString candidate = baseName + ext;
    int suffix = 2;
    while (used.count(candidate)) {
        candidate = QString("%1_%2%3").arg(baseName).arg(suffix++).arg(ext);
    }
    used.insert(candidate);
    return candidate;
}

} // namespace
#include <tuple>

namespace prs {

namespace {

constexpr float HEAD_RADIUS = BinauralHead::HEAD_RADIUS_M;
constexpr float EAR_OFFSET  = BinauralHead::HEAD_RADIUS_M;
constexpr int   SIMPLIFICATION_THRESHOLD = 500;
constexpr float SIMPLIFICATION_TARGET_RATIO = 0.3f;

void earPositions(const Listener* listener, Vec3f& headCenter, Vec3f& leftEar, Vec3f& rightEar, Vec3f& rightAxis) {
    if (!listener) return;
    headCenter = listener->position;
    Vec3f forward(1.0f, 0.0f, 0.0f);
    if (listener->orientation.has_value()) {
        const Vec3f& o = listener->orientation.value();
        if (o.squaredNorm() > 1e-12f)
            forward = o.normalized();
    }
    Vec3f up(0.0f, 0.0f, 1.0f);
    rightAxis = forward.cross(up);
    if (rightAxis.squaredNorm() < 1e-12f)
        rightAxis = Vec3f(0.0f, -1.0f, 0.0f);
    else
        rightAxis.normalize();
    leftEar  = headCenter - EAR_OFFSET * rightAxis;
    rightEar = headCenter + EAR_OFFSET * rightAxis;
}

// Projects centered image sources onto an ear using Woodworth creeping-wave delay and
// diffuse-field-equalized Brown & Duda (1998) spherical-head diffraction gain.
std::vector<ImageSource> projectImageSourcesToEar(
    const std::vector<ImageSource>& centerSources,
    const Vec3f& headCenter,
    const Vec3f& earNormal,
    float soundSpeed)
{
    std::vector<ImageSource> out = centerSources;
    for (auto& is : out) {
        Vec3f toSource = is.position - headCenter;
        float dist = toSource.norm();
        if (dist <= 1e-5f)
            continue;
        const float cosPsi = std::clamp((toSource / dist).dot(earNormal), -1.0f, 1.0f);
        is.delay = std::max(0.0f, is.delay + BinauralHead::woodworthDelayOffset(cosPsi, HEAD_RADIUS, soundSpeed));
        is.headCosPsi = cosPsi;
        is.hasHead = true;
        for (int b = 0; b < NUM_FREQ_BANDS; ++b) {
            is.attenuation[b] *= BinauralHead::sphericalHeadGain(
                static_cast<float>(FREQ_BANDS[b]), cosPsi, HEAD_RADIUS, soundSpeed);
        }
    }
    return out;
}

float chooseReceiverRadius(const std::vector<Wall>& walls) {
    if (walls.empty())
        return 0.35f;
    AABB box;
    for (const auto& w : walls) {
        box.expand(w.triangle.v0);
        box.expand(w.triangle.v1);
        box.expand(w.triangle.v2);
    }
    const Vec3f ext = box.extent();
    const float vol = std::max(0.0f, ext.x()) * std::max(0.0f, ext.y()) * std::max(0.0f, ext.z());
    if (vol < 1.0f)
        return 0.35f;
    return std::clamp(0.08f * std::cbrt(vol), 0.18f, 0.40f);
}

} // namespace

SimulationWorker::SimulationWorker(const Params& params, QObject* parent)
    : QObject(parent), params_(params) {}

void SimulationWorker::cancel() { cancelled_.store(true); }
bool SimulationWorker::isCancelled() const { return cancelled_.load(); }

void SimulationWorker::process() {
    QElapsedTimer totalTimer;
    totalTimer.start();

    auto& scene = params_.scene;
    if (!scene.hasMinimumObjects()) {
        emit error("Need at least 1 source and 1 listener");
        return;
    }

    emit progressChanged(0, "Building room geometry...");

    QElapsedTimer phaseTimer;
    phaseTimer.start();

    // Build walls with surface IDs for potential simplification
    std::vector<Wall> walls;
    std::vector<int> wallSurfaceIds;
    int surfaceIdx = 0;
    for (auto& wi : params_.walls) {
        for (int triIdx : wi.triangleIndices) {
            int baseVert = triIdx * 3;
            if (triIdx < 0 || baseVert + 2 >= static_cast<int>(params_.modelVertices.size())) continue;

            Wall wall;
            wall.triangle.v0 = params_.modelVertices[baseVert];
            wall.triangle.v1 = params_.modelVertices[baseVert + 1];
            wall.triangle.v2 = params_.modelVertices[baseVert + 2];
            Vec3f e1 = wall.triangle.v1 - wall.triangle.v0;
            Vec3f e2 = wall.triangle.v2 - wall.triangle.v0;
            wall.triangle.normal = e1.cross(e2).normalized();
            wall.absorption = wi.absorption;
            wall.scattering = wi.scattering;

            if (wall.area() > 1e-8f) {
                walls.push_back(wall);
                wallSurfaceIds.push_back(surfaceIdx);
            }
        }
        surfaceIdx++;
    }

    qInfo() << "Built" << walls.size() << "wall triangles in" << phaseTimer.elapsed() << "ms";

    // Mesh simplification for dense geometry
    if (params_.simplifyDenseMeshes && static_cast<int>(walls.size()) > SIMPLIFICATION_THRESHOLD) {
        phaseTimer.restart();
        int target = static_cast<int>(walls.size() * SIMPLIFICATION_TARGET_RATIO);
        target = std::max(target, SIMPLIFICATION_THRESHOLD);
        emit progressChanged(2, QString("Simplifying mesh (%1 -> %2 triangles)...")
            .arg(walls.size()).arg(target));
        walls = MeshSimplifier::simplify(walls, wallSurfaceIds, target);
        qInfo() << "Simplified to" << walls.size() << "triangles in" << phaseTimer.elapsed() << "ms";
    }

    if (isCancelled()) { emit error("Cancelled"); return; }

    // Build BVH
    phaseTimer.restart();
    emit progressChanged(5, "Building BVH acceleration structure...");
    Bvh bvh;
    bvh.build(walls);
    qInfo() << "BVH built in" << phaseTimer.elapsed() << "ms";

    if (isCancelled()) { emit error("Cancelled"); return; }

    QString outputDir = params_.outputDir;
    if (outputDir.isEmpty()) {
        QString timestamp = QDateTime::currentDateTime().toString("yyyy-MM-dd_HH-mm-ss");
        QString appDir = QCoreApplication::applicationDirPath();
        outputDir = QDir(appDir).filePath("outputs/simulation_" + timestamp);
    }
    if (!QDir().mkpath(outputDir)) {
        emit error(QString("Failed to create output directory: %1").arg(outputDir));
        return;
    }
    scene.saveToFile(QDir(outputDir).filePath("scene.json"));

    // Build list of listener indices to render
    std::vector<int> listenerIndices = params_.selectedListenerIndices;
    if (listenerIndices.empty()) {
        for (int i = 0; i < scene.listenerCount(); ++i)
            listenerIndices.push_back(i);
    }
    int numListeners = static_cast<int>(listenerIndices.size());

    // ========== DG solver path ==========
    if (params_.method == SimMethod::DG_2D || params_.method == SimMethod::DG_3D) {
        dg::DGParams dgParams;
        dgParams.method = (params_.method == SimMethod::DG_2D)
                        ? dg::DGMethod::DG_2D : dg::DGMethod::DG_3D;
        dgParams.polynomialOrder = params_.dgPolyOrder;
        dgParams.maxFrequency = params_.dgMaxFrequency;

        dg::DGSolver dgSolver;
        int totalPairsDG = scene.soundSourceCount() * numListeners;
        int pairsDoneDG = 0;

        for (int si = 0; si < scene.soundSourceCount(); ++si) {
            auto* source = scene.getSoundSource(si);
            if (!source) continue;
            if (isCancelled()) { emit error("Cancelled"); return; }

            AudioFile audioFile;
            if (!audioFile.load(QString::fromStdString(source->audioFile))) {
                qWarning() << "Failed to load:" << QString::fromStdString(source->audioFile);
                pairsDoneDG += numListeners;
                continue;
            }
            audioFile.applyVolume(source->volume);
            int srcFs = audioFile.sampleRate();
            int fs = (params_.sampleRateOverridden && params_.sampleRate > 0) ? params_.sampleRate : srcFs;
            if (fs <= 0) fs = DEFAULT_SAMPLE_RATE;
            std::vector<float> inputSamples = audioFile.samples();
            if (inputSamples.empty()) { pairsDoneDG += numListeners; continue; }
            if (srcFs > 0 && srcFs != fs) {
                inputSamples = SignalProcessing::resample(inputSamples, srcFs, fs);
            }

            std::set<QString> usedDgFilenames;
            for (int li : listenerIndices) {
                if (isCancelled()) { emit error("Cancelled"); return; }
                auto* listener = scene.getListener(li);
                if (!listener) continue;

                int pct = 10 + (pairsDoneDG * 80) / std::max(totalPairsDG, 1);
                emit progressChanged(pct, QString("DG: %1 -> %2")
                    .arg(QString::fromStdString(source->name),
                         QString::fromStdString(listener->name)));

                auto dgProgress = [this, pct, totalPairsDG](int subPct, const QString& msg) {
                    emit progressChanged(pct + subPct * 80 / (100 * std::max(totalPairsDG, 1)), msg);
                };
                auto dgCancel = [this]() -> bool { return isCancelled(); };

                auto dgResult = dgSolver.solve(
                    source->position, listener->position,
                    params_.walls, params_.modelVertices, bvh,
                    dgParams, dgProgress, dgCancel);

                if (isCancelled()) { emit error("Cancelled"); return; }
                if (!dgResult.error.isEmpty()) { emit error(dgResult.error); return; }
                if (dgResult.impulseResponse.empty()) {
                    ++pairsDoneDG;
                    continue;
                }

                int irFs = (dgResult.sampleRate > 0.0f) ? static_cast<int>(std::lround(dgResult.sampleRate)) : DEFAULT_SAMPLE_RATE;
                std::vector<float> ir = std::move(dgResult.impulseResponse);
                if (irFs > 0 && irFs != fs) {
                    ir = SignalProcessing::resample(ir, irFs, fs);
                }

                auto outMono = SignalProcessing::fftConvolve(inputSamples, ir);
                SignalProcessing::normalize(outMono, 0.95f);

                QString listenerName = sanitizeFilename(QString::fromStdString(listener->name));
                QString sourceName = sanitizeFilename(QString::fromStdString(source->name));
                QString filename = uniqueFilename(QString("%1_from_%2").arg(listenerName, sourceName), ".wav", usedDgFilenames);
                if (!RenderExports::saveMonoWav(QDir(outputDir).filePath(filename), fs, outMono))
                    qWarning() << "Failed to write" << filename;

                ++pairsDoneDG;
            }
        }

        qInfo() << "=== DG SIMULATION COMPLETE in" << totalTimer.elapsed() << "ms ===";
        emit progressChanged(100, QString("DG simulation complete! (%1s)")
            .arg(totalTimer.elapsed() / 1000.0, 0, 'f', 1));
        emit finished(outputDir);
        return;
    }

    // ========== Ray-tracing path (ISM + Monte Carlo) ==========
    int totalPairs = scene.soundSourceCount() * numListeners;
    int pairsDone = 0;
    int mixedFs = 0;

    struct MixedStereo { std::vector<float> left; std::vector<float> right; };
    struct RenderedPair {
        QString filename;
        int fs = DEFAULT_SAMPLE_RATE;
        std::vector<float> left;
        std::vector<float> right;
    };
    std::map<int, MixedStereo> mixedPerListener;
    std::vector<RenderedPair> renderedPairs;
    std::set<QString> usedFilenames;
    float globalPeak = 0.0f;
    QJsonArray metricsArray;

    // Shared across all source-listener pairs so the reflector plane BVH is built once
    ImageSourceMethod ism;
    std::vector<int> wallToPlane;
    int totalIsmPlanes = 0;
    ism.getPlaneMapping(walls, wallToPlane, totalIsmPlanes);

    RayTracer rt;
    const uint32_t baseSeed = params_.rayTracerSeed ? *params_.rayTracerSeed : std::random_device{}();
    if (params_.rayTracerSeed)
        rt.setSeed(*params_.rayTracerSeed);

    const float receiverRadius = chooseReceiverRadius(walls);
    const float soundSpeed = AirAbsorption::speedOfSound(params_.temperatureC);
    constexpr int kMaxBounces = 2000;
    constexpr float kMinEnergy = 1e-7f;
    auto cancelCheck = [this]() -> bool { return isCancelled(); };

    for (int si = 0; si < scene.soundSourceCount(); ++si) {
        auto* source = scene.getSoundSource(si);
        if (!source) continue;

        if (isCancelled()) { emit error("Cancelled"); return; }

        emit progressChanged(10 + pairsDone * 80 / std::max(totalPairs, 1),
            QString("Loading audio: %1").arg(QString::fromStdString(source->name)));

        AudioFile audioFile;
        if (!audioFile.load(QString::fromStdString(source->audioFile))) {
            qWarning() << "Failed to load:" << QString::fromStdString(source->audioFile);
            pairsDone += numListeners;
            continue;
        }
        audioFile.applyVolume(source->volume);

        int fs = (params_.sampleRateOverridden && params_.sampleRate > 0)
            ? params_.sampleRate
            : (mixedFs > 0 ? mixedFs : audioFile.sampleRate());
        if (mixedFs == 0)
            mixedFs = fs;

        std::vector<float> inputSamples = (audioFile.sampleRate() == fs)
            ? audioFile.samples()
            : SignalProcessing::resample(audioFile.samples(), audioFile.sampleRate(), fs);
        if (inputSamples.empty()) {
            qWarning() << "No samples loaded for source, skipping";
            pairsDone += numListeners;
            continue;
        }
        const Vec3f sourcePos = source->position;

        for (int li : listenerIndices) {
            if (isCancelled()) { emit error("Cancelled"); return; }

            auto* listener = scene.getListener(li);
            if (!listener) continue;

            const QString pairLabel = QString("%1 -> %2")
                .arg(QString::fromStdString(source->name),
                     QString::fromStdString(listener->name));
            auto emitPairProgress = [&](int subPct, const QString& stage) {
                int pct = 10 + ((pairsDone * 100 + subPct) * 80) / (100 * std::max(totalPairs, 1));
                emit progressChanged(pct, QString("%1: %2").arg(stage, pairLabel));
            };

            Vec3f headCenter, leftEar, rightEar, rightAxis;
            earPositions(listener, headCenter, leftEar, rightEar, rightAxis);
            const bool omniReceiver = params_.receiverModel == ReceiverModel::Omni;

            // Early reflections via beam-pruned coplanar ISM + BVH back-tracing at headCenter
            emitPairProgress(5, "Computing early reflections (ISM)");
            phaseTimer.restart();
            auto isCenterRaw = ism.compute(sourcePos, headCenter, walls, bvh,
                                           params_.maxOrder, cancelCheck,
                                           params_.airAbsorption, params_.temperatureC,
                                           params_.humidityPercent);
            if (isCancelled()) { emit error("Cancelled"); return; }

            std::vector<ImageSource> isLeft, isRight;
            if (omniReceiver) {
                isLeft = isCenterRaw;
            } else {
                isLeft  = projectImageSourcesToEar(isCenterRaw, headCenter, -rightAxis, soundSpeed);
                isRight = projectImageSourcesToEar(isCenterRaw, headCenter,  rightAxis, soundSpeed);
            }
            qInfo() << "  ISM:" << phaseTimer.elapsed() << "ms"
                    << "(sources:" << isCenterRaw.size() << ")";

            // Late reverberation & excluded specular facets via Monte Carlo ray tracing
            emitPairProgress(35, "Tracing rays");
            phaseTimer.restart();
            std::vector<RayContribution> rayLeft, rayRight;
            if (omniReceiver) {
                rayLeft = rt.trace(sourcePos, headCenter, walls, bvh,
                                   params_.nRays, receiverRadius, kMaxBounces, kMinEnergy,
                                   nullptr, 0.0f, params_.airAbsorption, cancelCheck,
                                   params_.maxOrder, &wallToPlane, totalIsmPlanes,
                                   params_.temperatureC, params_.humidityPercent);
            } else {
                std::tie(rayLeft, rayRight) = rt.traceStereo(
                    sourcePos, leftEar, rightEar, walls, bvh,
                    params_.nRays, receiverRadius, kMaxBounces, kMinEnergy,
                    &headCenter, HEAD_RADIUS, params_.airAbsorption, cancelCheck,
                    params_.maxOrder, &wallToPlane, totalIsmPlanes,
                    params_.temperatureC, params_.humidityPercent);
            }
            if (isCancelled()) { emit error("Cancelled"); return; }
            qInfo() << "  Ray tracing:" << phaseTimer.elapsed() << "ms"
                    << "(left:" << rayLeft.size() << "right:" << rayRight.size() << "contributions)";

            emitPairProgress(75, "Synthesizing RIR and convolving");
            phaseTimer.restart();
            RoomImpulseResponse rir;
            const uint32_t pairCarrierSeed = baseSeed * 2654435761u
                + static_cast<uint32_t>(si * 131 + li * 17);

            std::vector<float> impulseLeft, impulseRight;
            if (omniReceiver) {
                impulseLeft = rir.synthesizeBroadbandOmni(
                    isLeft, rayLeft, fs, params_.airAbsorption,
                    params_.temperatureC, params_.humidityPercent, pairCarrierSeed);
                impulseRight = impulseLeft;
            } else {
                std::tie(impulseLeft, impulseRight) = rir.synthesizeBroadbandStereo(
                    isLeft, isRight, rayLeft, rayRight, fs, params_.airAbsorption,
                    params_.temperatureC, params_.humidityPercent, pairCarrierSeed);
            }

            auto [outLeft, outRight] = SignalProcessing::fftConvolveStereo(inputSamples, impulseLeft, impulseRight);
            qInfo() << "  RIR + convolution:" << phaseTimer.elapsed() << "ms";

            if (isCancelled()) { emit error("Cancelled"); return; }
            emitPairProgress(95, "Computing metrics and saving audio");

            auto rtResult = AcousticMetrics::computeRT(impulseLeft, fs);
            auto splResult = AcousticMetrics::computeSPL(
                source->volume, isCenterRaw, rayLeft, params_.nRays);

            QJsonObject pairMetrics;
            pairMetrics["source"] = QString::fromStdString(source->name);
            pairMetrics["listener"] = QString::fromStdString(listener->name);
            if (rtResult.valid) {
                QJsonObject rtJson;
                rtJson["T20"] = static_cast<double>(rtResult.t20);
                rtJson["T30"] = static_cast<double>(rtResult.t30);
                rtJson["EDT"] = static_cast<double>(rtResult.edt);
                pairMetrics["reverberation_time"] = rtJson;
            }
            if (splResult.valid) {
                QJsonObject spl;
                spl["direct_dB"]    = static_cast<double>(splResult.directSPL);
                spl["reflected_dB"] = static_cast<double>(splResult.reflectedSPL);
                spl["total_dB"]     = static_cast<double>(splResult.totalSPL);
                spl["total_dBA"]    = static_cast<double>(splResult.totalSPL_A_weighted);
                spl["total_dBB"]    = static_cast<double>(splResult.totalSPL_B_weighted);
                spl["total_dBC"]    = static_cast<double>(splResult.totalSPL_C_weighted);
                pairMetrics["sound_pressure_level"] = spl;
            }
            metricsArray.append(pairMetrics);
            qInfo() << "  Metrics: T20=" << rtResult.t20 << "s T30=" << rtResult.t30
                    << "s SPL=" << splResult.totalSPL << "dB";

            if (outLeft.empty() && outRight.empty()) {
                ++pairsDone;
                continue;
            }
            if (outLeft.empty()) outLeft.resize(outRight.size(), 0.0f);
            if (outRight.empty()) outRight.resize(outLeft.size(), 0.0f);
            size_t outLen = std::max(outLeft.size(), outRight.size());
            outLeft.resize(outLen, 0.0f);
            outRight.resize(outLen, 0.0f);

            for (float& s : outLeft) {
                if (!std::isfinite(s)) s = 0.0f;
                globalPeak = std::max(globalPeak, std::abs(s));
            }
            for (float& s : outRight) {
                if (!std::isfinite(s)) s = 0.0f;
                globalPeak = std::max(globalPeak, std::abs(s));
            }

            MixedStereo& mix = mixedPerListener[li];
            size_t n = std::max(mix.left.size(), outLen);
            mix.left.resize(n, 0.0f);
            mix.right.resize(n, 0.0f);
            for (size_t i = 0; i < outLeft.size(); ++i) mix.left[i] += outLeft[i];
            for (size_t i = 0; i < outRight.size(); ++i) mix.right[i] += outRight[i];

            QString listenerName = sanitizeFilename(QString::fromStdString(listener->name));
            QString sourceName = sanitizeFilename(QString::fromStdString(source->name));
            QString filename = uniqueFilename(QString("%1_from_%2").arg(listenerName, sourceName), ".wav", usedFilenames);
            renderedPairs.push_back({filename, fs, std::move(outLeft), std::move(outRight)});

            ++pairsDone;
        }
    }

    // Apply one shared gain across all rendered stereo pairs (and mixes, clamped if summing exceeds headroom)
    float sharedGain = (globalPeak > 1e-12f && std::isfinite(globalPeak)) ? (0.95f / globalPeak) : 1.0f;
    for (auto& pair : renderedPairs) {
        for (float& s : pair.left)  s *= sharedGain;
        for (float& s : pair.right) s *= sharedGain;
        if (!RenderExports::saveStereoWav(QDir(outputDir).filePath(pair.filename), pair.fs, pair.left, pair.right))
            qWarning() << "Failed to write" << pair.filename;
    }

    if (scene.soundSourceCount() > 1) {
        float mixPeak = 0.0f;
        for (int li : listenerIndices) {
            auto it = mixedPerListener.find(li);
            if (it == mixedPerListener.end()) continue;
            for (float& s : it->second.left) {
                if (!std::isfinite(s)) s = 0.0f;
                mixPeak = std::max(mixPeak, std::abs(s));
            }
            for (float& s : it->second.right) {
                if (!std::isfinite(s)) s = 0.0f;
                mixPeak = std::max(mixPeak, std::abs(s));
            }
        }
        float mixGain = (mixPeak * sharedGain > 0.95f && mixPeak > 1e-12f && std::isfinite(mixPeak)) ? (0.95f / mixPeak) : sharedGain;
        int outMixFs = (mixedFs > 0) ? mixedFs : params_.sampleRate;
        for (int li : listenerIndices) {
            auto* listener = scene.getListener(li);
            if (!listener || mixedPerListener.find(li) == mixedPerListener.end()
                || mixedPerListener[li].left.empty()) continue;
            MixedStereo& m = mixedPerListener[li];
            for (float& s : m.left)  s *= mixGain;
            for (float& s : m.right) s *= mixGain;
            QString listenerName = sanitizeFilename(QString::fromStdString(listener->name));
            QString mixFilename = uniqueFilename(listenerName + "_mixed", ".wav", usedFilenames);
            RenderExports::saveStereoWav(QDir(outputDir).filePath(mixFilename), outMixFs, m.left, m.right);
        }
    }

    // Save metrics JSON
    if (!metricsArray.isEmpty()) {
        const int reportedRate = (mixedFs > 0) ? mixedFs : params_.sampleRate;
        QJsonObject metricsRoot;
        metricsRoot["version"] = SEICHE_VERSION;
        metricsRoot["timestamp"] = QDateTime::currentDateTime().toString(Qt::ISODate);
        metricsRoot["sample_rate"] = reportedRate;
        metricsRoot["pairs"] = metricsArray;

        if (RenderExports::saveJsonObject(QDir(outputDir).filePath("metrics.json"), metricsRoot))
            qInfo() << "Saved metrics for" << metricsArray.size() << "source-listener pairs";
        RenderExports::saveJsonObject(QDir(outputDir).filePath("summary.json"),
                                      RenderExports::buildMetricsSummary(metricsArray, reportedRate));
        RenderExports::saveMetricsCsv(QDir(outputDir).filePath("metrics.csv"), metricsArray);
    }

    qInfo() << "=== SIMULATION COMPLETE in" << totalTimer.elapsed() << "ms ===";
    emit progressChanged(100, QString("Simulation complete! (%1s)").arg(totalTimer.elapsed() / 1000.0, 0, 'f', 1));
    emit finished(outputDir);
}

} // namespace prs
