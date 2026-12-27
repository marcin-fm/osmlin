#include "MapDownloadStorage.h"

#include <QDir>
#include <QFileInfo>
#include <QLocale>
#include <QStorageInfo>
#include <algorithm>
#include <limits>

namespace MapDownloadStorage {

QString existingPath(const QString &path)
{
    auto directory = QDir::cleanPath(QDir(path).absolutePath());
    while (!QDir(directory).exists()) {
        const auto parent = QFileInfo(directory).absolutePath();
        if (parent == directory)
            break;
        directory = parent;
    }
    return directory;
}

qint64 requiredSpace(qint64 downloadSize, qint64 installedSize)
{
    const auto compressed = std::max<qint64>(0, downloadSize);
    const auto expanded = std::max<qint64>(0, installedSize);
    const auto max = std::numeric_limits<qint64>::max();
    return compressed > max - expanded ? max : compressed + expanded;
}

QVariantMap summary(const QString &path)
{
    QFileInfo directory(path);
    // On first use, the maps directory may not exist yet. Only use its data
    // directory, so an unavailable storage location cannot show another volume.
    if (!directory.exists() && !directory.isSymLink())
        directory.setFile(directory.absolutePath());
    if (!directory.isDir() || !directory.isReadable())
        return {};

    const QStorageInfo storage(directory.absoluteFilePath());
    const auto total = storage.bytesTotal();
    const auto available = storage.bytesAvailable();
    if (!storage.isValid() || !storage.isReady() || total <= 0 || available < 0 || available > total)
        return {};

    return {{QStringLiteral("freeSpace"), QLocale().formattedDataSize(available)},
            {QStringLiteral("usedFraction"), 1.0 - double(available) / double(total)}};
}

}
