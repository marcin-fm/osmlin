#include "StorageCopy.h"

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QStorageInfo>
#include <QUuid>

#include <cerrno>
#include <fcntl.h>
#include <limits>
#include <linux/fs.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <unistd.h>

namespace {
class ScopedFd {
public:
    explicit ScopedFd(int fd = -1) : m_fd(fd) {}
    ~ScopedFd() { if (m_fd >= 0) ::close(m_fd); }
    ScopedFd(const ScopedFd &) = delete;
    ScopedFd &operator=(const ScopedFd &) = delete;
    int get() const { return m_fd; }
    void reset(int fd) { if (m_fd >= 0) ::close(m_fd); m_fd = fd; }
private:
    int m_fd;
};

bool walkParent(ScopedFd &directory, const QStringList &parts)
{
    for (qsizetype i = 0; i + 1 < parts.size(); ++i) {
        if (parts[i].isEmpty() || parts[i] == QLatin1String(".") || parts[i] == QLatin1String(".."))
            return false;
        const int next = ::openat(directory.get(), QFile::encodeName(parts[i]).constData(),
                                  O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
        if (next < 0)
            return false;
        directory.reset(next);
    }
    return true;
}

int openSourceFile(int rootFd, const QString &relative)
{
    const auto parts = relative.split(u'/');
    if (parts.isEmpty())
        return -1;
    ScopedFd directory(::fcntl(rootFd, F_DUPFD_CLOEXEC, 0));
    if (directory.get() < 0 || !walkParent(directory, parts))
        return -1;
    const auto &name = parts.constLast();
    if (name.isEmpty() || name == QLatin1String(".") || name == QLatin1String(".."))
        return -1;
    return ::openat(directory.get(), QFile::encodeName(name).constData(),
                    O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK);
}

int openParent(int rootFd, const QString &relative)
{
    const auto parts = relative.split(u'/');
    ScopedFd directory(::fcntl(rootFd, F_DUPFD_CLOEXEC, 0));
    if (directory.get() < 0 || parts.isEmpty() || !walkParent(directory, parts))
        return -1;
    const QString &name = parts.constLast();
    if (name.isEmpty() || name == QLatin1String(".") || name == QLatin1String(".."))
        return -1;
    return ::fcntl(directory.get(), F_DUPFD_CLOEXEC, 0);
}

class TemporaryEntry {
public:
    TemporaryEntry(int parent, QByteArray name) : m_parent(parent), m_name(std::move(name)) {}
    ~TemporaryEntry() { if (!m_name.isEmpty()) ::unlinkat(m_parent, m_name.constData(), 0); }
    void release() { m_name.clear(); }
private:
    int m_parent;
    QByteArray m_name;
};

bool sameSource(const struct stat &a, const struct stat &b)
{
    return S_ISREG(a.st_mode) && S_ISREG(b.st_mode)
        && a.st_dev == b.st_dev && a.st_ino == b.st_ino && a.st_size == b.st_size
        && a.st_mtim.tv_sec == b.st_mtim.tv_sec && a.st_mtim.tv_nsec == b.st_mtim.tv_nsec
        && a.st_ctim.tv_sec == b.st_ctim.tv_sec && a.st_ctim.tv_nsec == b.st_ctim.tv_nsec;
}

bool sameDirectory(const struct stat &a, const struct stat &b)
{
    return S_ISDIR(a.st_mode) && S_ISDIR(b.st_mode)
        && a.st_dev == b.st_dev && a.st_ino == b.st_ino
        && a.st_mtim.tv_sec == b.st_mtim.tv_sec && a.st_mtim.tv_nsec == b.st_mtim.tv_nsec
        && a.st_ctim.tv_sec == b.st_ctim.tv_sec && a.st_ctim.tv_nsec == b.st_ctim.tv_nsec;
}

// One synchronous copy. The caller pins both roots for all three phases.
struct CopySession {
    const QString &from;
    const QString &to;
    const ScopedFd &sourceRoot;
    const ScopedFd &destinationRoot;
    const struct stat &sourceRootBefore;
    const StorageCopy::Progress &progress;
    const std::function<bool()> &shouldContinue;

    struct Entry { QString relative; qint64 size; struct stat snapshot; };
    QList<Entry> files;
    struct Directory { QString relative; struct stat snapshot; };
    QList<Directory> directories;
    QHash<QString, struct stat> createdDirectories;
    qint64 total = 0;
    qint64 copied = 0;

    StorageCopy::Result inventory();
    StorageCopy::Result publishFile(const Entry &entry);
    StorageCopy::Result revalidate() const;
    QString directoryProblem(const QString &relative = {}, bool all = false) const;
};

QString CopySession::directoryProblem(const QString &relative, bool all) const
{
    const auto sameIdentity = [](const struct stat &a, const struct stat &b) {
        return S_ISDIR(a.st_mode) && S_ISDIR(b.st_mode)
            && a.st_dev == b.st_dev && a.st_ino == b.st_ino;
    };
    ScopedFd namedSource(::open(QFile::encodeName(from).constData(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC));
    ScopedFd namedDestination(::open(QFile::encodeName(to).constData(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC));
    struct stat pinned {}, named {};
    if (namedSource.get() < 0 || ::fstat(sourceRoot.get(), &pinned) != 0
        || ::fstat(namedSource.get(), &named) != 0 || !sameIdentity(pinned, named))
        return QStringLiteral("Source directory changed during copy.");
    if (namedDestination.get() < 0 || ::fstat(destinationRoot.get(), &pinned) != 0
        || ::fstat(namedDestination.get(), &named) != 0 || !sameIdentity(pinned, named))
        return QStringLiteral("Destination directory changed during copy.");
    const auto check = [&](const QString &path, const struct stat &identity) -> QString {
        ScopedFd parent(openParent(destinationRoot.get(), path));
        if (parent.get() < 0)
            return QStringLiteral("Destination directory changed: %1").arg(path);
        ScopedFd current(::openat(parent.get(), QFile::encodeName(QFileInfo(path).fileName()).constData(),
                                  O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC));
        if (current.get() < 0 || ::fstat(current.get(), &named) != 0 || !sameIdentity(identity, named))
            return QStringLiteral("Destination directory changed: %1").arg(path);
        return {};
    };
    if (all) {
        for (auto it = createdDirectories.cbegin(); it != createdDirectories.cend(); ++it)
            if (const auto problem = check(it.key(), it.value()); !problem.isEmpty())
                return problem;
    } else {
        QString path = QFileInfo(relative).path();
        while (!path.isEmpty() && path != QStringLiteral(".")) {
            const auto it = createdDirectories.constFind(path);
            if (it == createdDirectories.cend())
                return QStringLiteral("Destination directory changed: %1").arg(path);
            if (const auto problem = check(path, it.value()); !problem.isEmpty())
                return problem;
            path = QFileInfo(path).path();
        }
    }
    return {};
}

StorageCopy::Result CopySession::inventory()
{
    QDirIterator it(from, QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot,
                    QDirIterator::Subdirectories);
    const QDir root(from);
    while (it.hasNext()) {
        if (shouldContinue && !shouldContinue())
            return {false, true, {}};
        it.next();
        const QFileInfo item = it.fileInfo();
        const auto relative = root.relativeFilePath(item.absoluteFilePath());
        if (item.isSymLink() || (!item.isDir() && !item.isFile()))
            return {false, false, QStringLiteral("Unsupported file in source: %1").arg(relative)};
        const QFileInfo target(QDir(to).filePath(relative));
        if (target.exists() || target.isSymLink())
            return {false, false, QStringLiteral("Destination already contains: %1").arg(relative)};
        if (item.isDir()) {
            struct stat snapshot {};
            if (!item.isReadable() || ::lstat(QFile::encodeName(item.absoluteFilePath()).constData(), &snapshot) != 0
                || !S_ISDIR(snapshot.st_mode))
                return {false, false, QStringLiteral("Cannot read directory: %1").arg(relative)};
            directories.append({relative, snapshot});
        } else {
            struct stat snapshot {};
            if (!item.isReadable() || ::lstat(QFile::encodeName(item.absoluteFilePath()).constData(), &snapshot) != 0
                || !S_ISREG(snapshot.st_mode) || snapshot.st_size != item.size()
                || item.size() > std::numeric_limits<qint64>::max() - total)
                return {false, false, QStringLiteral("Cannot read file: %1").arg(relative)};
            total += item.size();
            files.append({relative, item.size(), snapshot});
        }
    }
    const QStorageInfo storage(to);
    if (!storage.isValid() || !storage.isReady() || storage.isReadOnly()
        || (storage.bytesAvailable() >= 0 && storage.bytesAvailable() < total))
        return {false, false, QStringLiteral("Destination is unavailable or has insufficient space.")};
    return {true, false, {}};
}

// Only this file's temporary entry is discarded on failure. Previously
// published files and created directories remain at the destination.
StorageCopy::Result CopySession::publishFile(const Entry &entry)
{
    if (shouldContinue && !shouldContinue())
        return {false, true, {}};
    if (const auto problem = directoryProblem(entry.relative); !problem.isEmpty())
        return {false, false, problem};
    QFile input(QDir(from).filePath(entry.relative));
    ScopedFd parent(openParent(destinationRoot.get(), entry.relative));
    if (parent.get() < 0)
        return {false, false, QStringLiteral("Cannot copy file: %1").arg(entry.relative)};
    const QByteArray targetName = QFile::encodeName(QFileInfo(entry.relative).fileName());
    const QByteArray temporaryName = QByteArray(".osmlin-copy-")
        + QUuid::createUuid().toByteArray(QUuid::WithoutBraces);
    const int sourceFd = openSourceFile(sourceRoot.get(), entry.relative);
    if (sourceFd < 0)
        return {false, false, QStringLiteral("Cannot copy file: %1").arg(entry.relative)};
    struct stat sourceStat {};
    if (::fstat(sourceFd, &sourceStat) != 0 || !sameSource(entry.snapshot, sourceStat)
        || !input.open(sourceFd, QIODevice::ReadOnly, QFileDevice::AutoCloseHandle)) {
        ::close(sourceFd);
        return {false, false, QStringLiteral("Cannot copy file: %1").arg(entry.relative)};
    }
    const int outputFd = ::openat(parent.get(), temporaryName.constData(),
                                  O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
    if (outputFd < 0)
        return {false, false, QStringLiteral("Cannot copy file: %1").arg(entry.relative)};
    TemporaryEntry temporary(parent.get(), temporaryName);
    QFile output;
    if (!output.open(outputFd, QIODevice::WriteOnly, QFileDevice::AutoCloseHandle)) {
        ::close(outputFd);
        return {false, false, QStringLiteral("Cannot copy file: %1").arg(entry.relative)};
    }
    qint64 fileBytes = 0;
    while (!input.atEnd()) {
        if (shouldContinue && !shouldContinue())
            return {false, true, {}};
        if (const auto problem = directoryProblem(entry.relative); !problem.isEmpty())
            return {false, false, problem};
        const auto buffer = input.read(1024 * 1024);
        if (buffer.isEmpty() || output.write(buffer) != buffer.size())
            return {false, false, QStringLiteral("Error copying file: %1").arg(entry.relative)};
        fileBytes += buffer.size();
        copied += buffer.size();
        if (progress && !progress(copied, total, entry.relative))
            return {false, true, {}};
    }
    if (shouldContinue && !shouldContinue())
        return {false, true, {}};
    if (const auto problem = directoryProblem(entry.relative); !problem.isEmpty())
        return {false, false, problem};
    struct stat sourceAfter {};
    if (input.error() != QFileDevice::NoError || fileBytes != entry.size
        || ::fstat(input.handle(), &sourceAfter) != 0
        || !sameSource(sourceStat, sourceAfter)
        || !output.flush())
        return {false, false, QStringLiteral("Error completing file: %1").arg(entry.relative)};
    output.close();
    if (output.error() != QFileDevice::NoError)
        return {false, false, QStringLiteral("Error completing file: %1").arg(entry.relative)};
    if (const auto problem = directoryProblem(entry.relative); !problem.isEmpty())
        return {false, false, problem};
    ScopedFd currentParent(openParent(destinationRoot.get(), entry.relative));
    struct stat originalParent {}, currentParentStat {};
    if (currentParent.get() < 0 || ::fstat(parent.get(), &originalParent) != 0
        || ::fstat(currentParent.get(), &currentParentStat) != 0
        || originalParent.st_dev != currentParentStat.st_dev
        || originalParent.st_ino != currentParentStat.st_ino)
        return {false, false, QStringLiteral("Destination directory changed: %1").arg(entry.relative)};
    // A preflight existence check cannot protect a file created while copying.
    // Fail closed on filesystems that cannot perform an atomic no-replace rename.
    if (::syscall(SYS_renameat2, parent.get(), temporaryName.constData(), parent.get(),
                  targetName.constData(), RENAME_NOREPLACE) != 0) {
        if (errno == EEXIST)
            return {false, false, QStringLiteral("Destination already contains: %1").arg(entry.relative)};
        return {false, false, QStringLiteral("Error completing file: %1").arg(entry.relative)};
    }
    temporary.release();
    return {true, false, {}};
}

StorageCopy::Result CopySession::revalidate() const
{
    if (shouldContinue && !shouldContinue())
        return {false, true, {}};
    if (const auto problem = directoryProblem(); !problem.isEmpty())
        return {false, false, problem};
    for (const auto &entry : files) {
        if (shouldContinue && !shouldContinue())
            return {false, true, {}};
        if (const auto problem = directoryProblem(); !problem.isEmpty())
            return {false, false, problem};
        ScopedFd current(openSourceFile(sourceRoot.get(), entry.relative));
        struct stat snapshot {};
        if (current.get() < 0 || ::fstat(current.get(), &snapshot) != 0
            || !sameSource(entry.snapshot, snapshot))
            return {false, false, QStringLiteral("Source file changed: %1").arg(entry.relative)};
    }
    for (const auto &entry : directories) {
        ScopedFd parent(openParent(sourceRoot.get(), entry.relative));
        if (parent.get() < 0)
            return {false, false, QStringLiteral("Source directory changed: %1").arg(entry.relative)};
        const auto name = QFile::encodeName(QFileInfo(entry.relative).fileName());
        ScopedFd directory(::openat(parent.get(), name.constData(),
                                    O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC));
        struct stat current {};
        if (directory.get() < 0 || ::fstat(directory.get(), &current) != 0
            || !sameDirectory(entry.snapshot, current))
            return {false, false, QStringLiteral("Source directory changed: %1").arg(entry.relative)};
    }
    // The pinned descriptor remains usable even if its path was replaced.
    // Refuse to report success for a copy from a detached source root.
    ScopedFd currentSourceRoot(::open(QFile::encodeName(from).constData(),
                                      O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC));
    struct stat originalSourceRoot {}, finalSourceRoot {};
    if (currentSourceRoot.get() < 0 || ::fstat(sourceRoot.get(), &originalSourceRoot) != 0
        || ::fstat(currentSourceRoot.get(), &finalSourceRoot) != 0
        || originalSourceRoot.st_dev != finalSourceRoot.st_dev
        || originalSourceRoot.st_ino != finalSourceRoot.st_ino
        || sourceRootBefore.st_mtim.tv_sec != originalSourceRoot.st_mtim.tv_sec
        || sourceRootBefore.st_mtim.tv_nsec != originalSourceRoot.st_mtim.tv_nsec
        || sourceRootBefore.st_ctim.tv_sec != originalSourceRoot.st_ctim.tv_sec
        || sourceRootBefore.st_ctim.tv_nsec != originalSourceRoot.st_ctim.tv_nsec)
        return {false, false, QStringLiteral("Source directory changed during copy.")};
    // Detect a selected root that was replaced or moved during the copy.
    // This is a best-effort check, not an atomic guarantee against a rename
    // immediately after the check.
    ScopedFd currentRoot(::open(QFile::encodeName(to).constData(),
                                O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC));
    struct stat originalRoot {}, finalRoot {};
    if (currentRoot.get() < 0 || ::fstat(destinationRoot.get(), &originalRoot) != 0
        || ::fstat(currentRoot.get(), &finalRoot) != 0
        || originalRoot.st_dev != finalRoot.st_dev || originalRoot.st_ino != finalRoot.st_ino)
        return {false, false, QStringLiteral("Destination directory changed during copy.")};
    if (const auto problem = directoryProblem({}, true); !problem.isEmpty())
        return {false, false, problem};
    return {true, false, {}};
}
}

StorageCopy::Result StorageCopy::copy(const QString &source, const QString &destination, Progress progress,
                                      std::function<bool()> shouldContinue)
{
    const QFileInfo sourceInfo(source);
    const QFileInfo destinationInfo(destination);
    if (!sourceInfo.isDir() || sourceInfo.isSymLink() || !sourceInfo.isReadable())
        return {false, false, QStringLiteral("The source directory is unavailable.")};
    // Require an existing directory: silently creating a missing removable mount
    // would copy to the underlying filesystem instead of the selected device.
    if (!destinationInfo.isDir() || destinationInfo.isSymLink() || !destinationInfo.isWritable())
        return {false, false, QStringLiteral("The destination directory is unavailable or not writable.")};
    const QString from = sourceInfo.canonicalFilePath();
    const QString to = destinationInfo.canonicalFilePath();
    const auto containsPath = [](const QString &parent, const QString &child) {
        return child == parent || child.startsWith(parent == QLatin1String("/") ? parent : parent + u'/');
    };
    if (containsPath(from, to) || containsPath(to, from))
        return {false, false, QStringLiteral("The source and destination must not overlap.")};
    ScopedFd sourceRoot(::open(QFile::encodeName(from).constData(),
                               O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC));
    if (sourceRoot.get() < 0)
        return {false, false, QStringLiteral("The source directory is unavailable.")};
    struct stat sourceRootBefore {};
    if (::fstat(sourceRoot.get(), &sourceRootBefore) != 0)
        return {false, false, QStringLiteral("The source directory is unavailable.")};
    ScopedFd destinationRoot(::open(QFile::encodeName(to).constData(),
                                    O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC));
    if (destinationRoot.get() < 0)
        return {false, false, QStringLiteral("The destination directory is unavailable or not writable.")};

    CopySession session{from, to, sourceRoot, destinationRoot, sourceRootBefore,
                         progress, shouldContinue, {}, {}, {}};
    const auto inventory = session.inventory();
    if (!inventory.success)
        return inventory;
    if (progress && !progress(0, session.total, {}))
        return {false, true, {}};

    for (const auto &entry : session.directories) {
        if (shouldContinue && !shouldContinue())
            return {false, true, {}};
        if (const auto problem = session.directoryProblem(entry.relative); !problem.isEmpty())
            return {false, false, problem};
        const auto &directory = entry.relative;
        ScopedFd parent(openParent(destinationRoot.get(), directory));
        const QByteArray name = QFile::encodeName(QFileInfo(directory).fileName());
        if (parent.get() < 0 || ::mkdirat(parent.get(), name.constData(), 0777) != 0)
            return {false, false, QStringLiteral("Cannot create directory: %1").arg(directory)};
        struct stat created {};
        if (::fstatat(parent.get(), name.constData(), &created, AT_SYMLINK_NOFOLLOW) != 0 || !S_ISDIR(created.st_mode))
            return {false, false, QStringLiteral("Cannot inspect directory: %1").arg(directory)};
        session.createdDirectories.insert(directory, created);
    }
    for (const auto &entry : session.files) {
        const auto result = session.publishFile(entry);
        if (!result.success)
            return result;
    }
    return session.revalidate();
}
