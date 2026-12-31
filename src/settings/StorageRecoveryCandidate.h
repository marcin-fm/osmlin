#pragma once

#include <QDir>
#include <QFileInfo>
#include <QStorageInfo>
#include <QString>

struct StorageRecoveryCandidate {
    QString path;
    QByteArray device;
    QString error;
};

// Read-only candidate inspection. A successful result is not user consent and
// must be revalidated under the initialization lock immediately before commit.
inline StorageRecoveryCandidate inspectStorageRecoveryCandidate(const QString &path)
{
    if (!QDir::isAbsolutePath(path))
        return {{}, {}, QStringLiteral("Select an absolute folder path.")};
    if (path.split(u'/', Qt::SkipEmptyParts).contains(QStringLiteral("..")))
        return {{}, {}, QStringLiteral("The selected path contains a parent traversal.")};
    const QFileInfo info(path);
    if (!info.exists() || !info.isDir() || !info.isReadable() || !info.isWritable())
        return {{}, {}, QStringLiteral("The selected folder is unavailable or not writable.")};
    auto current = QDir(QDir::cleanPath(path));
    for (;;) {
        if (QFileInfo(current.absolutePath()).isSymLink())
            return {{}, {}, QStringLiteral("The selected path contains a symbolic link.")};
        const auto previous = current.absolutePath();
        if (!current.cdUp() || current.absolutePath() == previous)
            break;
    }
    const auto canonical = info.canonicalFilePath();
    const QStorageInfo mount(canonical);
    if (canonical.isEmpty() || !mount.isValid() || !mount.isReady() || mount.isReadOnly()
        || mount.device().isEmpty())
        return {{}, {}, QStringLiteral("The selected storage device is unavailable.")};
    if (canonical == QDir::cleanPath(mount.rootPath()))
        return {{}, {}, QStringLiteral("Select a folder within the device, not its mount point.")};
    return {canonical, mount.device(), {}};
}
