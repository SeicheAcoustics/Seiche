#include "ResourcePath.h"
#include <QCoreApplication>
#include <QDir>
#include <QFile>

namespace prs {

QString resourcePath(const QString& relativePath) {
    QString cleanRel = relativePath;
    while (cleanRel.startsWith('/'))
        cleanRel.remove(0, 1);

    // First try Qt resource system
    QString qrcPath = ":/" + cleanRel;
    if (QFile::exists(qrcPath)) return qrcPath;

    // Then try relative to the executable
    QString appDir = QCoreApplication::applicationDirPath();
    QString fullPath = QDir(appDir).filePath(cleanRel);
    if (QFile::exists(fullPath)) return fullPath;

#ifdef Q_OS_MACOS
    // Standard macOS bundle Resources directory
    QString macRes = QDir(appDir).filePath("../Resources/" + cleanRel);
    if (QFile::exists(macRes)) return macRes;
#elif defined(Q_OS_LINUX)
    // Standard Linux install prefix share directory
    QString linuxRes = QDir(appDir).filePath("../share/Seiche/" + cleanRel);
    if (QFile::exists(linuxRes)) return linuxRes;
#endif

    // Fallback: relative to current directory
    return relativePath;
}

QString resolveMaterialTexturePath(const QString& storedPath) {
    if (storedPath.isEmpty())
        return {};
    if (QFile::exists(storedPath))
        return storedPath;
    QString viaResource = resourcePath(storedPath);
    if (QFile::exists(viaResource))
        return viaResource;
    return storedPath;
}

} // namespace prs
