#pragma once

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QStorageInfo>
#include <QString>
#include <sys/stat.h>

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

// This snapshot binds a confirmation to the selected directory itself, not
// merely to the filesystem device shown in the confirmation dialog.
struct StorageRecoverySelection {
    StorageRecoveryCandidate candidate;
    quint64 deviceId = 0;
    quint64 inode = 0;
};

template<typename ReadIdentity>
inline StorageRecoverySelection inspectRecoverySelectionWith(const QString &path, ReadIdentity readIdentity)
{
    const auto candidate = inspectStorageRecoveryCandidate(path);
    if (!candidate.error.isEmpty())
        return {candidate, 0, 0};
    struct stat identity {};
    if (readIdentity(QFile::encodeName(candidate.path).constData(), &identity) != 0
        || !S_ISDIR(identity.st_mode))
        return {{{}, {}, QStringLiteral("The selected folder identity cannot be read.")}, 0, 0};
    return {candidate, quint64(identity.st_dev), quint64(identity.st_ino)};
}

inline StorageRecoverySelection inspectRecoverySelection(const QString &path)
{
    return inspectRecoverySelectionWith(path, [](const char *name, struct stat *identity) {
        return ::lstat(name, identity);
    });
}

inline bool recoverySelectionUnchanged(const StorageRecoverySelection &confirmed,
                                       const StorageRecoverySelection &current)
{
    return !confirmed.candidate.path.isEmpty() && confirmed.inode != 0
        && confirmed.candidate.error.isEmpty() && current.candidate.error.isEmpty()
        && confirmed.candidate.path == current.candidate.path
        && confirmed.candidate.device == current.candidate.device
        && confirmed.deviceId == current.deviceId && confirmed.inode == current.inode;
}

inline bool recoveryPathsOverlap(const QString &first, const QString &second)
{
    const auto invalid = [](const QString &path) {
        return path.isEmpty() || !QDir::isAbsolutePath(path) || path == QStringLiteral("/")
            || QDir::cleanPath(path) != path;
    };
    if (invalid(first) || invalid(second))
        return true;
    const auto contains = [](const QString &parent, const QString &child) {
        return child == parent || child.startsWith(parent + u'/');
    };
    return contains(first, second) || contains(second, first);
}
