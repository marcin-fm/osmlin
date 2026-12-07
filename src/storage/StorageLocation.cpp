#include "StorageLocation.h"
#include "StorageCopy.h"

#include <QCoreApplication>
#include <QDir>
#include <QEventLoop>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QLocale>
#include <QStorageInfo>
#include <QUuid>
#include <QtConcurrentRun>

namespace {
const QString dataKey = QStringLiteral("storage/data");
const QString mediaKey = QStringLiteral("storage/media");
const QString pendingParent = QStringLiteral("storage/pendingParent");
const QString pendingMedia = QStringLiteral("storage/pendingMedia");
const QString dataDevice = QStringLiteral("storage/dataDevice");
const QString mediaDevice = QStringLiteral("storage/mediaDevice");

bool availableOnDevice(const QString &path, const QByteArray &device)
{
    const QFileInfo info(path);
    if (info.isSymLink() || !info.isDir() || !info.isReadable() || !info.isWritable())
        return false;
    const QStorageInfo mount(path);
    return mount.isValid() && mount.isReady() && !mount.isReadOnly()
        && (device.isEmpty() || mount.device() == device);
}

bool containsPath(const QString &parent, const QString &child)
{
    return child == parent || child.startsWith(parent == QLatin1String("/") ? parent : parent + u'/');
}
}

StorageLocation::StorageLocation(QSettings &settings, QString defaultPath)
    : m_settings(settings), m_defaultPath(QDir(defaultPath).absolutePath())
{
}

QString StorageLocation::dataPath() const
{
    return m_settings.value(dataKey, m_defaultPath).toString();
}

QString StorageLocation::mediaPath() const
{
    return m_settings.value(mediaKey, QDir(dataPath()).filePath(QStringLiteral("avnotes"))).toString();
}

bool StorageLocation::available() const
{
    const auto data = dataPath();
    if (!m_settings.contains(dataKey) && !QDir().mkpath(data))
        return false;
    if (!availableOnDevice(data, m_settings.value(dataDevice).toByteArray()))
        return false;
    if (m_settings.contains(mediaKey)
        && !availableOnDevice(mediaPath(), m_settings.value(mediaDevice).toByteArray()))
        return false;
    return true;
}

bool StorageLocation::retryAvailable()
{
    const bool ready = available();
    setError(ready ? QString() : tr("The selected storage is still unavailable. Reconnect it and try again."));
    return ready;
}

bool StorageLocation::pending() const
{
    return !m_settings.value(pendingParent).toString().isEmpty();
}

void StorageLocation::setError(QString error)
{
    m_error = std::move(error);
    emit changed();
}

QUrl StorageLocation::folderUrl(const QString &path) const
{
    const QFileInfo folder(path);
    if (!folder.isAbsolute() || !folder.isDir() || !folder.isReadable())
        return {};
    return QUrl::fromLocalFile(folder.absoluteFilePath());
}

QString StorageLocation::localFolderPath(const QUrl &directory) const
{
    return directory.isLocalFile() ? directory.toLocalFile() : QString();
}

QUrl StorageLocation::parentFolderUrl(const QUrl &directory) const
{
    if (!directory.isLocalFile())
        return {};
    QDir dir(directory.toLocalFile());
    if (dir.isRoot() || !dir.cdUp())
        return {};
    return QUrl::fromLocalFile(dir.absolutePath());
}

QString StorageLocation::spaceDescription(const QUrl &directory) const
{
    if (!directory.isLocalFile())
        return {};
    return pathSpaceDescription(directory.toLocalFile());
}

QString StorageLocation::pathSpaceDescription(const QString &path) const
{
    QFileInfo info(path);
    if (!info.isAbsolute())
        return {};
    while (!info.exists()) {
        const QString parent = info.dir().absolutePath();
        if (parent == info.absoluteFilePath())
            return {};
        info.setFile(parent);
    }
    const QStorageInfo mount(info.absoluteFilePath());
    if (!mount.isValid() || !mount.isReady() || mount.bytesAvailable() < 0 || mount.bytesTotal() < 0)
        return {};
    const QLocale locale;
    return tr("%1 available of %2")
        .arg(locale.formattedDataSize(mount.bytesAvailable()), locale.formattedDataSize(mount.bytesTotal()));
}

bool StorageLocation::schedule(const QUrl &directory, bool media)
{
    if (m_busy) {
        setError(tr("A storage copy is already in progress."));
        return false;
    }
    if (!available()) {
        setError(tr("The current storage is unavailable. Reconnect it and try again."));
        return false;
    }
    const QFileInfo parent(directory.toLocalFile());
    if (!directory.isLocalFile() || !parent.isDir() || parent.isSymLink()
        || !availableOnDevice(parent.absoluteFilePath(), {})) {
        setError(tr("Choose an existing writable local directory."));
        return false;
    }
    const QString source = media ? mediaPath() : dataPath();
    if (media && !QFileInfo::exists(source) && !QDir().mkpath(source)) {
        setError(tr("Could not create the current media directory."));
        return false;
    }
    const QString from = QFileInfo(source).exists()
        ? QFileInfo(source).canonicalFilePath() : QDir::cleanPath(QFileInfo(source).absoluteFilePath());
    const QString to = parent.canonicalFilePath();
    if (from.isEmpty() || to.isEmpty() || containsPath(from, to) || containsPath(to, from)) {
        setError(tr("Choose a directory outside the current storage location."));
        return false;
    }
    // A media source nested in the data tree is fine, but a separate media
    // destination must not be hidden inside it.
    if (media && containsPath(QFileInfo(dataPath()).canonicalFilePath(), to)) {
        setError(tr("Choose a media directory outside the data location."));
        return false;
    }
    if (!media && m_settings.contains(mediaKey)) {
        const QString separate = QFileInfo(mediaPath()).canonicalFilePath();
        if (containsPath(to, separate) || containsPath(separate, to)) {
            setError(tr("Choose a data directory outside the separate media location."));
            return false;
        }
    }
    const auto oldParent = m_settings.value(pendingParent);
    const auto oldMedia = m_settings.value(pendingMedia);
    const auto oldDevice = m_settings.value(QStringLiteral("storage/pendingDevice"));
    m_settings.setValue(pendingParent, to);
    m_settings.setValue(pendingMedia, media);
    m_settings.setValue(QStringLiteral("storage/pendingDevice"), QStorageInfo(to).device());
    m_settings.sync();
    if (m_settings.status() != QSettings::NoError) {
        const auto restore = [this](const QString &key, const QVariant &value) {
            if (value.isValid()) m_settings.setValue(key, value);
            else m_settings.remove(key);
        };
        restore(pendingParent, oldParent);
        restore(pendingMedia, oldMedia);
        restore(QStringLiteral("storage/pendingDevice"), oldDevice);
        setError(tr("Could not save the requested storage change."));
        return false;
    }
    setError({});
    return true;
}

bool StorageLocation::cancelPending()
{
    if (m_busy)
        return false;
    const auto parent = m_settings.value(pendingParent);
    const auto media = m_settings.value(pendingMedia);
    const auto device = m_settings.value(QStringLiteral("storage/pendingDevice"));
    m_settings.remove(pendingParent);
    m_settings.remove(pendingMedia);
    m_settings.remove(QStringLiteral("storage/pendingDevice"));
    m_settings.sync();
    if (m_settings.status() != QSettings::NoError) {
        if (parent.isValid()) m_settings.setValue(pendingParent, parent);
        if (media.isValid()) m_settings.setValue(pendingMedia, media);
        if (device.isValid()) m_settings.setValue(QStringLiteral("storage/pendingDevice"), device);
        setError(tr("Could not save cancellation of the storage change."));
        return false;
    }
    setError({});
    return true;
}

void StorageLocation::cancelCopy()
{
    m_cancel.store(true);
}

bool StorageLocation::migrate()
{
    if (m_busy)
        return false;
    if (!pending())
        return true;
    const auto parent = m_settings.value(pendingParent).toString();
    const auto device = m_settings.value(QStringLiteral("storage/pendingDevice")).toByteArray();
    const bool media = m_settings.value(pendingMedia).toBool();
    if (!available() || !availableOnDevice(parent, device)) {
        setError(tr("The source or selected storage is unavailable. Reconnect it and try again."));
        return false;
    }
    const QString source = media ? mediaPath() : dataPath();
    // Capture before the copy: the settings file itself may become inaccessible
    // while copying, and QSettings can then refresh its cache from an empty path.
    QMap<QString, QVariant> oldValues;
    for (const auto &key : m_settings.allKeys())
        oldValues.insert(key, m_settings.value(key));
    const QString id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    const QString name = QStringLiteral("osmlin-%1").arg(id);
    if (!QDir(parent).mkdir(name)) {
        setError(tr("Could not create a directory on the selected storage."));
        return false;
    }
    const QString target = QDir(parent).filePath(name);
    const QByteArray sourceDevice = QStorageInfo(source).device();
    std::atomic_bool disconnected{false};
    m_cancel.store(false);
    m_busy = true;
    m_progress = 0;
    m_currentFile.clear();
    m_error.clear();
    const auto generation = ++m_copyGeneration;
    emit changed();
    QFutureWatcher<StorageCopy::Result> watcher;
    QEventLoop loop;
    connect(&watcher, &QFutureWatcherBase::finished, &loop, &QEventLoop::quit);
    watcher.setFuture(QtConcurrent::run([this, source, target, parent, device, sourceDevice, generation, &disconnected] {
        const auto canContinue = [this, source, parent, device, sourceDevice, &disconnected] {
            if (!availableOnDevice(source, sourceDevice) || !availableOnDevice(parent, device)) {
                disconnected.store(true);
                return false;
            }
            return !m_cancel.load();
        };
        return StorageCopy::copy(source, target, [this, generation, &canContinue]
                                 (qint64 copied, qint64 total, const QString &file) {
            if (!canContinue())
                return false;
            const double value = total > 0 ? double(copied) / double(total) : 1;
            QMetaObject::invokeMethod(this, [this, value, file, generation] {
                if (m_busy && m_copyGeneration == generation) {
                    m_progress = value;
                    m_currentFile = file;
                    emit changed();
                }
            }, Qt::QueuedConnection);
            return true;
        }, canContinue);
    }));
    if (!watcher.isFinished())
        loop.exec();
    const auto result = watcher.result();
    if (!result.success || !availableOnDevice(source, sourceDevice) || !availableOnDevice(parent, device)) {
        m_busy = false;
        setError(disconnected.load() || !availableOnDevice(source, sourceDevice)
                     || !availableOnDevice(parent, device)
                 ? tr("The source or selected storage became unavailable. Original files were retained.")
            : result.cancelled ? tr("Migration cancelled. Original files were retained.")
            : result.error.isEmpty() ? tr("The selected storage became unavailable.") : result.error);
        return false;
    }
#ifdef OSMLIN_STORAGE_TEST_BARRIER
    if (m_beforeCommitForTest)
        m_beforeCommitForTest(target);
#endif
    if (m_cancel.load()) {
        m_busy = false;
        setError(tr("Migration cancelled. Original files were retained."));
        return false;
    }
    if (!availableOnDevice(source, sourceDevice) || !availableOnDevice(parent, device)
        || !availableOnDevice(target, device)) {
        m_busy = false;
        setError(tr("The source or selected storage became unavailable. Original files were retained."));
        return false;
    }
    // Keep an in-memory snapshot so a failed settings write cannot make this
    // process use a destination that was never durably selected.
    // QSettings sync is the commit point. Originals and incomplete copies are
    // intentionally retained, including across a crash before this point.
    QMap<QString, QVariant> restoreValues;
    const auto rememberMigrationValue = [this, &oldValues, &restoreValues](const QString &key) {
        if (restoreValues.contains(key))
            return;
        // A copy-time edit should survive a failed commit. If QSettings lost
        // its cache after the backing directory disappeared, use the snapshot
        // taken before copying rather than forgetting the original value.
        restoreValues.insert(key, m_settings.contains(key) ? m_settings.value(key) : oldValues.value(key));
    };
    const auto setMigrationValue = [this, &rememberMigrationValue](const QString &key, const QVariant &value) {
        rememberMigrationValue(key);
        m_settings.setValue(key, value);
    };
    const auto removeMigrationValue = [this, &rememberMigrationValue](const QString &key) {
        rememberMigrationValue(key);
        m_settings.remove(key);
    };
    setMigrationValue(media ? mediaKey : dataKey, target);
    setMigrationValue(media ? mediaDevice : dataDevice, device);
    if (!media) {
        const auto relocate = [&source, &target](const QString &path) {
            if (path == source)
                return target;
            return path.startsWith(source + u'/') ? target + path.mid(source.size()) : path;
        };
        auto books = m_settings.value(QStringLiteral("travel/books")).toStringList();
        for (auto &book : books)
            book = relocate(book);
        setMigrationValue(QStringLiteral("travel/books"), books);
        for (const auto &key : m_settings.allKeys()) {
            if (key.startsWith(QLatin1String("quickActions/"))
                && key.endsWith(QLatin1String("/options/tracks.showhide"))) {
                auto paths = m_settings.value(key).toStringList();
                const auto original = paths;
                for (auto &path : paths)
                    path = relocate(path);
                if (paths != original)
                    setMigrationValue(key, paths);
                continue;
            }
            if (key.startsWith(QLatin1String("quickActions/"))
                && key.endsWith(QLatin1String("/savedOptions/gpx.add"))) {
                auto options = m_settings.value(key).toMap();
                const auto old = options.value(QStringLiteral("track")).toString();
                const auto replacement = relocate(old);
                if (old != replacement) {
                    options.insert(QStringLiteral("track"), replacement);
                    setMigrationValue(key, options);
                }
                continue;
            }
            if (!key.startsWith(QLatin1String("map/"))
                && !key.startsWith(QLatin1String("profiles/"))
                && key != QLatin1String("astronomy/catalogPath")
                && key != QLatin1String("weather/file"))
                continue;
            const auto value = m_settings.value(key);
            if (value.metaType().id() == QMetaType::QString) {
                const auto old = value.toString();
                const auto replacement = relocate(old);
                if (old != replacement)
                    setMigrationValue(key, replacement);
            } else if (value.metaType().id() == QMetaType::QStringList) {
                auto paths = value.toStringList();
                const auto original = paths;
                for (auto &path : paths)
                    path = relocate(path);
                if (paths != original)
                    setMigrationValue(key, paths);
            }
        }
        auto weather = m_settings.value(QStringLiteral("weatherRegions/installed")).toMap();
        for (auto it = weather.begin(); it != weather.end(); ++it) {
            auto region = it.value().toMap();
            if (region.contains(QStringLiteral("path"))) {
                const auto old = region.value(QStringLiteral("path")).toString();
                const auto replacement = relocate(old);
                if (old != replacement) {
                    region.insert(QStringLiteral("path"), replacement);
                    it.value() = region;
                }
            }
        }
        if (m_settings.contains(QStringLiteral("weatherRegions/installed")))
            setMigrationValue(QStringLiteral("weatherRegions/installed"), weather);
        auto saved = m_settings.value(QStringLiteral("travel/saved")).toList();
        for (auto &item : saved) {
            auto article = item.toMap();
            if (article.contains(QStringLiteral("book")))
                article.insert(QStringLiteral("book"), relocate(article.value(QStringLiteral("book")).toString()));
            item = article;
        }
        setMigrationValue(QStringLiteral("travel/saved"), saved);
    }
    removeMigrationValue(pendingParent);
    removeMigrationValue(pendingMedia);
    removeMigrationValue(QStringLiteral("storage/pendingDevice"));
    m_settings.sync();
    if (m_settings.status() != QSettings::NoError) {
        for (auto it = restoreValues.cbegin(); it != restoreValues.cend(); ++it) {
            if (it.value().isValid())
                m_settings.setValue(it.key(), it.value());
            else
                m_settings.remove(it.key());
        }
        m_busy = false;
        setError(tr("Could not save the new location. Original files were retained."));
        return false;
    }
    m_busy = false;
    setError({});
    return true;
}
