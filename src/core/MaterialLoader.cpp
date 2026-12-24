#include "MaterialLoader.h"

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <algorithm>
#include <cmath>

namespace prs {

std::vector<MaterialCategory> MaterialLoader::loadFromDirectory(const QString& dirPath) {
    std::vector<MaterialCategory> categories;
    QDir root(dirPath);
    if (!root.exists()) return categories;

    // Walk nested folders; a category name is its path, e.g. "Wall Treatments/Curtains Fabrics".
    QStringList subDirs;
    QDirIterator it(dirPath, QDir::Dirs | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        it.next();
        subDirs << root.relativeFilePath(it.fileInfo().absoluteFilePath());
    }
    subDirs.sort();

    for (const QString& sub : subDirs) {
        QDir catDir(root.filePath(sub));
        QStringList matFiles = catDir.entryList({"*.mat"}, QDir::Files, QDir::Name);
        if (matFiles.isEmpty()) continue;

        MaterialCategory category;
        // Convert each folder name to display name (e.g. "masonry_walls" -> "Masonry Walls")
        QStringList segments;
        for (QString displayName : sub.split('/')) {
            displayName.replace('_', ' ');
            QStringList words = displayName.split(' ', Qt::SkipEmptyParts);
            for (auto& w : words)
                if (!w.isEmpty()) w[0] = w[0].toUpper();
            segments << words.join(' ');
        }
        category.name = segments.join('/').toStdString();

        for (const QString& file : matFiles) {
            auto mat = loadFromFile(catDir.filePath(file));
            if (mat) {
                if (mat->category.empty())
                    mat->category = segments.first().toStdString();
                category.materials.push_back(std::move(*mat));
            }
        }

        if (!category.materials.empty())
            categories.push_back(std::move(category));
    }

    // Also load .mat files directly in the root (uncategorized)
    QStringList rootFiles = root.entryList({"*.mat"}, QDir::Files, QDir::Name);
    if (!rootFiles.isEmpty()) {
        MaterialCategory uncategorized;
        uncategorized.name = "Other";
        for (const QString& file : rootFiles) {
            auto mat = loadFromFile(root.filePath(file));
            if (mat) {
                if (mat->category.empty())
                    mat->category = "Other";
                uncategorized.materials.push_back(std::move(*mat));
            }
        }
        if (!uncategorized.materials.empty())
            categories.push_back(std::move(uncategorized));
    }

    return categories;
}

std::optional<Material> MaterialLoader::loadFromFile(const QString& filePath) {
    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly))
        return std::nullopt;

    QJsonParseError err;
    QJsonDocument doc = QJsonDocument::fromJson(file.readAll(), &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject())
        return std::nullopt;

    QJsonObject obj = doc.object();
    Material mat;
    const QString nameStr = obj["name"].toString();
    mat.name = (nameStr.isEmpty() ? QFileInfo(filePath).baseName() : nameStr).toStdString();
    mat.category = obj["category"].toString().toStdString();
    mat.thickness = obj["thickness"].toString().toStdString();
    const double scat = obj["scattering"].toDouble(0.1);
    mat.scattering = std::isfinite(scat) ? std::clamp(static_cast<float>(scat), 0.0f, 1.0f) : 0.1f;
    mat.texturePath = obj["texture"].toString().toStdString();

    if (obj.contains("absorption") && obj["absorption"].isObject()) {
        QJsonObject abs = obj["absorption"].toObject();
        for (int i = 0; i < NUM_FREQ_BANDS; ++i) {
            QString key = QString::number(FREQ_BANDS[i]);
            if (abs.contains(key)) {
                const double a = abs[key].toDouble(0.2);
                mat.absorption[i] = std::isfinite(a) ? std::clamp(static_cast<float>(a), 0.0f, 1.0f) : 0.2f;
            }
        }
    }

    if (obj.contains("color") && obj["color"].isArray()) {
        QJsonArray c = obj["color"].toArray();
        if (c.size() >= 3) {
            mat.color = {std::clamp(c[0].toInt(160), 0, 255),
                         std::clamp(c[1].toInt(160), 0, 255),
                         std::clamp(c[2].toInt(160), 0, 255)};
        }
    }

    return mat;
}

bool MaterialLoader::saveToFile(const QString& filePath, const Material& material) {
    QJsonObject obj;
    obj["name"] = QString::fromStdString(material.name);
    obj["category"] = QString::fromStdString(material.category);
    obj["thickness"] = QString::fromStdString(material.thickness);
    obj["scattering"] = static_cast<double>(std::clamp(material.scattering, 0.0f, 1.0f));
    obj["texture"] = QString::fromStdString(material.texturePath);

    QJsonObject abs;
    for (int i = 0; i < NUM_FREQ_BANDS; ++i)
        abs[QString::number(FREQ_BANDS[i])] = static_cast<double>(std::clamp(material.absorption[i], 0.0f, 1.0f));
    obj["absorption"] = abs;

    QJsonArray c;
    c.append(std::clamp(material.color[0], 0, 255));
    c.append(std::clamp(material.color[1], 0, 255));
    c.append(std::clamp(material.color[2], 0, 255));
    obj["color"] = c;

    QDir().mkpath(QFileInfo(filePath).absolutePath());
    QSaveFile file(filePath);
    if (!file.open(QIODevice::WriteOnly))
        return false;

    const QByteArray bytes = QJsonDocument(obj).toJson(QJsonDocument::Indented);
    if (file.write(bytes) != bytes.size()) {
        file.cancelWriting();
        return false;
    }
    return file.commit();
}

} // namespace prs
