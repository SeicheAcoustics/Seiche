#include "acoustics/RenderOptions.h"
#include "acoustics/RenderPipeline.h"
#include "acoustics/SimulationWorker.h"
#include "core/ProjectFile.h"
#include "rendering/MeshData.h"
#include "rendering/SurfaceGrouper.h"

#include <QCommandLineOption>
#include <QCommandLineParser>
#include <QCoreApplication>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTextStream>

#include <cmath>
#include <vector>

namespace {

bool parseOnOff(const QString& value, bool* out) {
    const QString normalized = value.trimmed().toLower();
    if (normalized == "on" || normalized == "true" || normalized == "1") {
        *out = true;
        return true;
    }
    if (normalized == "off" || normalized == "false" || normalized == "0") {
        *out = false;
        return true;
    }
    return false;
}

bool parseMethod(const QString& value, prs::RenderMethod* out) {
    const QString normalized = value.trimmed().toLower();
    if (normalized == "ray") {
        *out = prs::RenderMethod::RayTracing;
        return true;
    }
    if (normalized == "dg2d") {
        *out = prs::RenderMethod::DG_2D;
        return true;
    }
    if (normalized == "dg3d") {
        *out = prs::RenderMethod::DG_3D;
        return true;
    }
    return false;
}

bool parseReceiverModel(const QString& value, prs::ReceiverModel* out) {
    const QString normalized = value.trimmed().toLower();
    if (normalized == "binaural") {
        *out = prs::ReceiverModel::Binaural;
        return true;
    }
    if (normalized == "omni") {
        *out = prs::ReceiverModel::Omni;
        return true;
    }
    return false;
}

// One JSON entry per surface, in the index order that .room surfaceMaterials uses,
// so tools can build a project's materials from the mesh's OBJ material names.
QJsonArray describeSurfaces(const prs::MeshData& mesh) {
    const auto featureEdges = prs::SurfaceGrouper::computeFeatureEdges(mesh);
    const auto surfaces = prs::SurfaceGrouper::groupTrianglesIntoSurfaces(mesh, featureEdges);
    const auto& triangles = mesh.triangles();
    const auto& materialNames = mesh.triangleMaterialNames();

    QJsonArray out;
    for (int index = 0; index < static_cast<int>(surfaces.size()); ++index) {
        double area = 0.0;
        for (int t : surfaces[index]) {
            const auto& tri = triangles[t];
            area += 0.5 * static_cast<double>((tri.v1 - tri.v0).cross(tri.v2 - tri.v0).norm());
        }
        const int firstTriangle = *surfaces[index].begin();
        QJsonObject entry;
        entry["index"] = index;
        entry["materialName"] = materialNames.empty()
            ? QString() : QString::fromStdString(materialNames[firstTriangle]);
        entry["triangleCount"] = static_cast<int>(surfaces[index].size());
        entry["area"] = area;
        out.append(entry);
    }
    return out;
}

void printError(const QString& message) {
    QTextStream err(stderr);
    err << message << '\n';
    err.flush();
}

} // namespace

int main(int argc, char* argv[]) {
    QCoreApplication app(argc, argv);
    QCoreApplication::setApplicationName("SeicheCLI");
    QCoreApplication::setApplicationVersion(SEICHE_VERSION);

    QCommandLineParser parser;
    parser.setApplicationDescription("Headless render entry point for Seiche");
    parser.addHelpOption();
    parser.addVersionOption();

    QCommandLineOption projectOpt(QStringList() << "p" << "project", "Project file to render.", "file");
    QCommandLineOption outputOpt(QStringList() << "o" << "output", "Output directory.", "dir");
    QCommandLineOption methodOpt("method", "Render method: ray, dg2d, or dg3d.", "method");
    QCommandLineOption maxOrderOpt("max-order", "Maximum ray tracing order.", "order");
    QCommandLineOption nRaysOpt("n-rays", "Number of rays.", "count");
    QCommandLineOption scatteringOpt("scattering", "Scattering coefficient.", "value");
    QCommandLineOption airAbsorptionOpt("air-absorption", "Air absorption on or off.", "state");
    QCommandLineOption temperatureOpt("temperature", "Air temperature in Celsius (default 20.0).", "celsius");
    QCommandLineOption humidityOpt("humidity", "Relative humidity in percent (default 50.0).", "percent");
    QCommandLineOption dgPolyOpt("dg-poly-order", "DG polynomial order.", "order");
    QCommandLineOption dgFreqOpt("dg-max-frequency", "DG maximum frequency.", "hz");
    QCommandLineOption sampleRateOpt("sample-rate", "Override sample rate.", "hz");
    QCommandLineOption receiverOpt("receiver", "Receiver model: binaural (default) or omni.", "model");
    QCommandLineOption meshSimplificationOpt("mesh-simplification",
        "Decimate meshes above 500 triangles: on (default) or off.", "state");
    QCommandLineOption seedOpt("seed", "Seed for reproducible ray tracing.", "n");
    QCommandLineOption listSurfacesOpt("list-surfaces",
        "Print the mesh's surfaces (index, OBJ material, triangle count, area) as JSON and exit.", "mesh");

    parser.addOption(projectOpt);
    parser.addOption(outputOpt);
    parser.addOption(methodOpt);
    parser.addOption(maxOrderOpt);
    parser.addOption(nRaysOpt);
    parser.addOption(scatteringOpt);
    parser.addOption(airAbsorptionOpt);
    parser.addOption(temperatureOpt);
    parser.addOption(humidityOpt);
    parser.addOption(dgPolyOpt);
    parser.addOption(dgFreqOpt);
    parser.addOption(sampleRateOpt);
    parser.addOption(receiverOpt);
    parser.addOption(meshSimplificationOpt);
    parser.addOption(seedOpt);
    parser.addOption(listSurfacesOpt);

    parser.process(app);

    if (parser.isSet(listSurfacesOpt)) {
        prs::MeshData mesh;
        if (!mesh.load(parser.value(listSurfacesOpt))) {
            printError(QString("Failed to load mesh: %1").arg(parser.value(listSurfacesOpt)));
            return 1;
        }
        QTextStream(stdout) << QJsonDocument(describeSurfaces(mesh)).toJson(QJsonDocument::Indented);
        return 0;
    }

    if (!parser.isSet(projectOpt)) {
        printError("Missing required --project <file.room> argument.");
        return 1;
    }

    const QString projectPath = QFileInfo(parser.value(projectOpt)).absoluteFilePath();
    auto project = prs::ProjectFile::load(projectPath);
    if (!project) {
        printError(QString("Failed to load project: %1").arg(projectPath));
        return 1;
    }

    prs::RenderOptions options;
    if (parser.isSet(methodOpt) && !parseMethod(parser.value(methodOpt), &options.method)) {
        printError("Invalid --method value. Use ray, dg2d, or dg3d.");
        return 1;
    }
    if (parser.isSet(maxOrderOpt)) {
        bool ok = false;
        options.maxOrder = parser.value(maxOrderOpt).toInt(&ok);
        if (!ok || options.maxOrder < 0) {
            printError("Invalid --max-order value. Use a non-negative integer.");
            return 1;
        }
    }
    if (parser.isSet(nRaysOpt)) {
        bool ok = false;
        options.nRays = parser.value(nRaysOpt).toInt(&ok);
        if (!ok || options.nRays < 0) {
            printError("Invalid --n-rays value. Use a non-negative integer.");
            return 1;
        }
    }
    if (parser.isSet(scatteringOpt)) {
        bool ok = false;
        options.scattering = parser.value(scatteringOpt).toFloat(&ok);
        if (!ok || !std::isfinite(options.scattering) || options.scattering < 0.0f || options.scattering > 1.0f) {
            printError("Invalid --scattering value. Use a number in [0, 1].");
            return 1;
        }
    }
    if (parser.isSet(airAbsorptionOpt) && !parseOnOff(parser.value(airAbsorptionOpt), &options.airAbsorption)) {
        printError("Invalid --air-absorption value. Use on or off.");
        return 1;
    }
    if (parser.isSet(temperatureOpt)) {
        bool ok = false;
        options.temperatureC = parser.value(temperatureOpt).toFloat(&ok);
        if (!ok || !std::isfinite(options.temperatureC) || options.temperatureC < -40.0f || options.temperatureC > 60.0f) {
            printError("Invalid --temperature value. Use Celsius in [-40, 60].");
            return 1;
        }
    }
    if (parser.isSet(humidityOpt)) {
        bool ok = false;
        options.humidityPercent = parser.value(humidityOpt).toFloat(&ok);
        if (!ok || !std::isfinite(options.humidityPercent) || options.humidityPercent < 1.0f || options.humidityPercent > 100.0f) {
            printError("Invalid --humidity value. Use percentage in [1, 100].");
            return 1;
        }
    }
    if (parser.isSet(dgPolyOpt)) {
        bool ok = false;
        options.dgPolyOrder = parser.value(dgPolyOpt).toInt(&ok);
        if (!ok || options.dgPolyOrder < 1 || options.dgPolyOrder > 6) {
            printError("Invalid --dg-poly-order value. Use an integer in [1, 6].");
            return 1;
        }
    }
    if (parser.isSet(dgFreqOpt)) {
        bool ok = false;
        options.dgMaxFrequency = parser.value(dgFreqOpt).toFloat(&ok);
        if (!ok || !std::isfinite(options.dgMaxFrequency) || options.dgMaxFrequency <= 0.0f) {
            printError("Invalid --dg-max-frequency value. Use a positive number in Hz.");
            return 1;
        }
    }
    if (parser.isSet(sampleRateOpt)) {
        bool ok = false;
        options.sampleRate = parser.value(sampleRateOpt).toInt(&ok);
        if (!ok || options.sampleRate <= 0) {
            printError("Invalid --sample-rate value. Use a positive integer in Hz.");
            return 1;
        }
        options.sampleRateOverridden = true;
    }
    if (parser.isSet(receiverOpt) && !parseReceiverModel(parser.value(receiverOpt), &options.receiverModel)) {
        printError("Invalid --receiver value. Use binaural or omni.");
        return 1;
    }
    if (parser.isSet(meshSimplificationOpt)
        && !parseOnOff(parser.value(meshSimplificationOpt), &options.simplifyDenseMeshes)) {
        printError("Invalid --mesh-simplification value. Use on or off.");
        return 1;
    }
    if (parser.isSet(seedOpt)) {
        bool parsed = false;
        const uint seed = parser.value(seedOpt).toUInt(&parsed);
        if (!parsed) {
            printError("Invalid --seed value. Use a non-negative integer.");
            return 1;
        }
        options.rayTracerSeed = seed;
    }

    const QString outputDir =
        parser.isSet(outputOpt) ? QFileInfo(parser.value(outputOpt)).absoluteFilePath() : QString();

    prs::SimulationWorker::Params params;
    QString error;
    if (!prs::RenderPipeline::buildSimulationParams(projectPath, *project, options, {}, outputDir, &params, &error)) {
        printError(error.isEmpty() ? QString("Failed to prepare render parameters for %1").arg(projectPath) : error);
        return 1;
    }

    prs::SimulationWorker worker(params);
    QString workerError;
    QString finishedDir;
    int lastPercent = -1;
    QTextStream out(stdout);
    QObject::connect(&worker, &prs::SimulationWorker::error, [&](const QString& message) { workerError = message; });
    QObject::connect(&worker, &prs::SimulationWorker::finished, [&](const QString& dir) { finishedDir = dir; });
    QObject::connect(&worker, &prs::SimulationWorker::progressChanged, [&](int percent, const QString& message) {
        if (percent == lastPercent) return;  // DG emits many sub-steps per percent
        lastPercent = percent;
        out << '[' << percent << "%] " << message << Qt::endl;
    });
    worker.process();

    if (!workerError.isEmpty()) {
        printError(workerError);
        return 1;
    }

    out << "Output: " << finishedDir << Qt::endl;
    return 0;
}
