#pragma once

#include "StorageRecoveryReview.h"
#include "desktop/DesktopActivation.h"

#include <QJsonDocument>
#include <QJsonObject>
#include <QScopeGuard>
#include <QSettings>
#include <QUuid>

// Draft first-install protocol for cooperating instances in a private directory.
// Only separate, already existing, explicitly confirmed folders are supported.
// No legacy adoption, migration, automatic repair or application startup here.
class FirstSetup
{
public:
    enum class Result { Cancelled, Conflict, Recovery, DurabilityUnknown, Completed };
    enum class Step { Pending, Preferences, Completed };
    using Selection = StorageRecoverySelection;
    using Confirm = std::function<bool(const Selection &, const Selection &)>;
    using Sync = std::function<bool(Step, int)>;

    FirstSetup(const DesktopActivation &owner, const QString &root)
        : m_owner(owner), m_generation(owner.setupGeneration()), m_root(root) {}

    Result create(StorageRecoveryReview &review, Selection data, Selection media,
                  const Confirm &confirm, const Sync &syncDirectory) const
    {
        const auto reset = qScopeGuard([&] { review.cancel(); });
        const auto fresh = [&] {
            return valid(data, media) && m_owner.inspectOwnedSetup() == SetupInventory::Empty
                && review.reviewed() && review.review(data, media);
        };
        if (!fresh())
            return Result::Conflict;
        if (!confirm(data, media))
            return Result::Cancelled;
        if (!fresh())
            return Result::Conflict;

        const int dir = ::open(QFile::encodeName(m_root).constData(), O_DIRECTORY | O_NOFOLLOW | O_RDONLY | O_CLOEXEC);
        if (dir < 0)
            return Result::Conflict;
        const auto closeDir = qScopeGuard([dir] { ::close(dir); });
        const auto id = QUuid::createUuid().toString(QUuid::WithoutBraces);
        const auto pending = record(id, data, media, false);
        if (!fresh() || !publish(dir, pending, false))
            return Result::Conflict;
        if (!syncDirectory(Step::Pending, dir) || ::fsync(dir))
            return Result::DurabilityUnknown;
        const auto stillPending = [&] {
            return valid(data, media) && review.reviewed() && review.review(data, media)
                && readRecord() == pending;
        };
        if (!stillPending())
            return Result::Recovery;
        const int reserved = ::openat(dir, config, O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC | O_WRONLY, 0600);
        if (reserved < 0)
            return Result::Recovery;
        if (::close(reserved) != 0)
            return Result::Recovery;
        {
            QSettings settings(path(config), QSettings::IniFormat);
            settings.setFallbacksEnabled(false);
            settings.setValue("setup/id", id);
            settings.setValue("storage/data", data.candidate.path);
            settings.setValue("storage/dataDevice", data.candidate.device);
            settings.setValue("storage/media", media.candidate.path);
            settings.setValue("storage/mediaDevice", media.candidate.device);
            settings.sync();
            if (settings.status() != QSettings::NoError)
                return Result::Recovery;
        }
        if (!syncFile(dir, config) || !syncDirectory(Step::Preferences, dir) || ::fsync(dir))
            return Result::DurabilityUnknown;
        if (!stillPending() || !matches(id, data, media)
            || !publish(dir, record(id, data, media, true), true))
            return Result::Recovery;
        if (!syncDirectory(Step::Completed, dir) || !owned() || ::fsync(dir))
            return Result::DurabilityUnknown;
        return reopen();
    }

    Result reopen() const
    {
        if (!owned())
            return Result::Recovery;
        const auto bytes = readRecord();
        const auto object = QJsonDocument::fromJson(bytes).object();
        const auto id = object.value("id").toString();
        if (QUuid(id).isNull() || object.value("state") != QStringLiteral("completed"))
            return Result::Recovery;
        const auto data = inspectRecoverySelection(object.value("data").toObject().value("path").toString());
        const auto media = inspectRecoverySelection(object.value("media").toObject().value("path").toString());
        if (!valid(data, media) || bytes != record(id, data, media, true) || !matches(id, data, media))
            return Result::Recovery;
        const int dir = ::open(QFile::encodeName(m_root).constData(), O_DIRECTORY | O_NOFOLLOW | O_RDONLY | O_CLOEXEC);
        if (dir < 0)
            return Result::Recovery;
        const auto closeDir = qScopeGuard([dir] { ::close(dir); });
        if (!syncFile(dir, config) || !syncFile(dir, state) || ::fsync(dir))
            return Result::DurabilityUnknown;
        return valid(data, media) && readRecord() == bytes && matches(id, data, media)
            ? Result::Completed : Result::Recovery;
    }

private:
    static constexpr auto config = "settings-v1.ini";
    static constexpr auto state = "setup-v1.json";
    const DesktopActivation &m_owner;
    const quint64 m_generation;
    QString m_root;
    QString path(const char *name) const { return QDir(m_root).filePath(QString::fromLatin1(name)); }

    bool owned() const
    {
        struct stat info {};
        return m_generation && m_owner.setupGeneration() == m_generation
            && m_owner.ownsSetupDirectory(m_root) && QFileInfo(m_root).canonicalFilePath() == m_root
            && ::lstat(QFile::encodeName(m_root).constData(), &info) == 0
            && info.st_uid == ::geteuid() && !(info.st_mode & 0077);
    }

    bool valid(const Selection &data, const Selection &media) const
    {
        return owned() && !recoveryPathsOverlap(data.candidate.path, media.candidate.path)
            && !recoveryPathsOverlap(m_root, data.candidate.path)
            && !recoveryPathsOverlap(m_root, media.candidate.path)
            && (data.deviceId != media.deviceId || data.inode != media.inode)
            && recoverySelectionUnchanged(data, inspectRecoverySelection(data.candidate.path))
            && recoverySelectionUnchanged(media, inspectRecoverySelection(media.candidate.path));
    }

    static QByteArray record(const QString &id, const Selection &data, const Selection &media, bool completed)
    {
        const auto location = [](const Selection &item) {
            return QJsonObject{{"path", item.candidate.path},
                               {"device", QString::fromLatin1(item.candidate.device.toBase64())},
                               {"dev", QString::number(item.deviceId)}, {"ino", QString::number(item.inode)}};
        };
        return QJsonDocument(QJsonObject{{"id", id}, {"file", QString::fromLatin1(config)},
            {"state", completed ? "completed" : "pending"}, {"data", location(data)},
            {"media", location(media)}}).toJson(QJsonDocument::Compact);
    }

    static bool privateFile(const QString &name)
    {
        struct stat info {};
        return ::lstat(QFile::encodeName(name).constData(), &info) == 0 && S_ISREG(info.st_mode)
            && info.st_uid == ::geteuid() && info.st_nlink == 1 && !(info.st_mode & 0077);
    }

    QByteArray readRecord() const
    {
        QFile file(path(state));
        if (!privateFile(file.fileName()) || !file.open(QIODevice::ReadOnly) || file.size() > 65536)
            return {};
        const auto bytes = file.read(65537);
        return bytes.size() == file.size() && file.error() == QFile::NoError ? bytes : QByteArray{};
    }

    bool matches(const QString &id, const Selection &data, const Selection &media) const
    {
        if (!privateFile(path(config)))
            return false;
        QSettings settings(path(config), QSettings::IniFormat);
        settings.setFallbacksEnabled(false);
        return settings.value("setup/id").toString() == id
            && settings.value("storage/data").toString() == data.candidate.path
            && settings.value("storage/dataDevice").toByteArray() == data.candidate.device
            && settings.value("storage/media").toString() == media.candidate.path
            && settings.value("storage/mediaDevice").toByteArray() == media.candidate.device
            && !settings.contains("storage/pendingParent") && !settings.contains("storage/pendingMedia")
            && !settings.contains("storage/pendingDevice") && settings.status() == QSettings::NoError;
    }

    static bool syncFile(int dir, const char *name)
    {
        const int fd = ::openat(dir, name, O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
        if (fd < 0)
            return false;
        const bool synced = ::fsync(fd) == 0;
        return ::close(fd) == 0 && synced;
    }

    // Keep the inode open through publication. Unsupported filesystems fail
    // closed. A crash before rename leaves a pending record and a reviewable
    // staged completion; never remove a file merely because of its name.
    static bool publish(int dir, const QByteArray &bytes, bool replacePending)
    {
        const int fd = ::openat(dir, ".", O_TMPFILE | O_RDWR | O_CLOEXEC, 0600);
        if (fd < 0)
            return false;
        const auto closeFile = qScopeGuard([fd] { ::close(fd); });
        if (::write(fd, bytes.constData(), bytes.size()) != bytes.size() || ::fsync(fd))
            return false;
        const auto source = QByteArray("/proc/self/fd/") + QByteArray::number(fd);
        const auto name = replacePending ? "setup-v1.next" : state;
        if (::linkat(AT_FDCWD, source.constData(), dir, name, AT_SYMLINK_FOLLOW))
            return false;
        return !replacePending || ::renameat(dir, name, dir, state) == 0;
    }
};
