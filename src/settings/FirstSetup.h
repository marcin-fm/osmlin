#pragma once

#include "StorageRecoveryReview.h"
#include "desktop/DesktopActivation.h"

#include <QJsonDocument>
#include <QJsonObject>
#include <QScopeGuard>
#include <QSettings>
#include <QUuid>

// Draft first-install protocol for cooperating instances in a private directory.
// Supports either separate confirmed folders or fresh default data and derived media.
// No legacy adoption, migration, automatic repair or application startup here.
class FirstSetup
{
public:
    enum class Result { Cancelled, Conflict, Recovery, DurabilityUnknown, Completed };
    enum class Step { Pending, Preferences, Completed, DataCreated, MediaCreated };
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
        return finish(dir, id, pending, data, media, &review, {}, syncDirectory);
    }

    // The caller supplies the expected AppDataLocation, independent of the record.
    // Do not infer consent for pre-existing data, even an empty directory.
    Result createDefaults(const QString &expected, const std::function<bool(QString, QString)> &confirm,
                          const Sync &syncDirectory) const
    {
        const auto parent = inspectRecoverySelection(QFileInfo(expected).absolutePath());
        const auto mediaPath = expected + "/avnotes";
        const auto absent = [&] {
            struct stat info {};
            return owned() && expected == parent.candidate.path + "/osmlin"
                && !recoveryPathsOverlap(m_root, expected)
                && recoverySelectionUnchanged(parent, inspectRecoverySelection(parent.candidate.path))
                && ::lstat(QFile::encodeName(expected).constData(), &info) == -1 && errno == ENOENT;
        };
        const auto fresh = [&] { return absent() && m_owner.inspectOwnedSetup() == SetupInventory::Empty; };
        if (!fresh())
            return Result::Conflict;
        if (!confirm(expected, mediaPath))
            return Result::Cancelled;
        if (!fresh())
            return Result::Conflict;
        const int dir = openDirectory(m_root);
        const int base = openDirectory(parent.candidate.path);
        const auto closeDirs = qScopeGuard([&] {
            if (dir >= 0) ::close(dir);
            if (base >= 0) ::close(base);
        });
        const auto id = QUuid::createUuid().toString(QUuid::WithoutBraces);
        const auto pending = QJsonDocument(QJsonObject{{"id", id}, {"state", "pending"},
            {"file", config}, {"mode", "fresh-defaults"}, {"parent", location(parent)},
            {"data", expected}, {"media", mediaPath}}).toJson(QJsonDocument::Compact);
        if (dir < 0 || base < 0 || !fresh() || !publish(dir, pending, false))
            return Result::Conflict;
        if (!syncDirectory(Step::Pending, dir) || ::fsync(dir))
            return Result::DurabilityUnknown;
        if (!absent() || !inventoryMatches(SetupFiles::Pending) || readRecord() != pending
            || ::mkdirat(base, "osmlin", 0700))
            return Result::Recovery;
        const int folder = openDirectory(expected);
        if (folder < 0)
            return Result::Recovery;
        const auto closeFolder = qScopeGuard([&] { ::close(folder); });
        const auto data = inspectRecoverySelection(expected);
        if (::fsync(folder) || ::fsync(base) || !syncDirectory(Step::DataCreated, base))
            return Result::DurabilityUnknown;
        if (!inventoryMatches(SetupFiles::Pending) || readRecord() != pending || data.deviceId != parent.deviceId
            || !recoverySelectionUnchanged(parent, inspectRecoverySelection(parent.candidate.path))
            || !recoverySelectionUnchanged(data, inspectRecoverySelection(expected))
            || ::mkdirat(folder, "avnotes", 0700))
            return Result::Recovery;
        const auto media = inspectRecoverySelection(mediaPath);
        const int notes = openDirectory(mediaPath);
        if (notes < 0)
            return Result::Recovery;
        const auto closeNotes = qScopeGuard([&] { ::close(notes); });
        if (::fsync(notes) || ::fsync(folder) || !syncDirectory(Step::MediaCreated, folder))
            return Result::DurabilityUnknown;
        return finish(dir, id, pending, data, media, nullptr, expected, syncDirectory);
    }

private:
    static int openDirectory(const QString &path)
    {
        return ::open(QFile::encodeName(path).constData(), O_DIRECTORY | O_NOFOLLOW | O_RDONLY | O_CLOEXEC);
    }

    Result finish(int dir, const QString &id, const QByteArray &pending, const Selection &data,
                  const Selection &media, StorageRecoveryReview *review, const QString &expected,
                  const Sync &syncDirectory) const
    {
        const bool derived = !expected.isEmpty();
        const auto stillPending = [&] {
            return valid(data, media, expected)
                && (derived || (review && review->reviewed() && review->review(data, media)))
                && readRecord() == pending;
        };
        if (!stillPending() || !inventoryMatches(SetupFiles::Pending))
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
            if (!derived) {
                settings.setValue("storage/media", media.candidate.path);
                settings.setValue("storage/mediaDevice", media.candidate.device);
            }
            settings.sync();
            if (settings.status() != QSettings::NoError)
                return Result::Recovery;
        }
        if (!syncFile(dir, config) || !syncDirectory(Step::Preferences, dir) || ::fsync(dir))
            return Result::DurabilityUnknown;
        if (!stillPending() || !inventoryMatches(SetupFiles::Preferences) || !matches(id, data, media, derived)
            || !publish(dir, record(id, data, media, true, derived), true))
            return Result::Recovery;
        if (!syncDirectory(Step::Completed, dir) || !owned() || ::fsync(dir))
            return Result::DurabilityUnknown;
        return reopen(expected);
    }

public:
    Result reopen(const QString &expected = {}) const
    {
        if (!inventoryMatches(SetupFiles::Preferences))
            return Result::Recovery;
        const auto bytes = readRecord();
        const auto object = QJsonDocument::fromJson(bytes).object();
        const auto id = object.value("id").toString();
        if (QUuid(id).isNull() || object.value("state") != QStringLiteral("completed"))
            return Result::Recovery;
        const auto data = inspectRecoverySelection(object.value("data").toObject().value("path").toString());
        const auto media = inspectRecoverySelection(object.value("media").toObject().value("path").toString());
        const bool derived = !expected.isEmpty();
        if (!valid(data, media, expected) || bytes != record(id, data, media, true, derived)
            || !matches(id, data, media, derived))
            return Result::Recovery;
        const int dir = ::open(QFile::encodeName(m_root).constData(), O_DIRECTORY | O_NOFOLLOW | O_RDONLY | O_CLOEXEC);
        if (dir < 0)
            return Result::Recovery;
        const auto closeDir = qScopeGuard([dir] { ::close(dir); });
        if (!syncFile(dir, config) || !syncFile(dir, state) || ::fsync(dir))
            return Result::DurabilityUnknown;
        return inventoryMatches(SetupFiles::Preferences) && valid(data, media, expected)
            && readRecord() == bytes && matches(id, data, media, derived)
            ? Result::Completed : Result::Recovery;
    }

private:
    friend class SetupSelector;
    friend class SyntheticMove;
    static constexpr auto config = "settings-v1.ini";
    static constexpr auto state = "setup-v1.json";
    const DesktopActivation &m_owner;
    const quint64 m_generation;
    QString m_root;
    QString path(const char *name) const { return QDir(m_root).filePath(QString::fromLatin1(name)); }

    bool inventoryMatches(SetupFiles files) const
    {
        return owned() && m_owner.inspectOwnedSetup(files) == SetupInventory::Empty;
    }

    bool owned() const
    {
        struct stat info {};
        return m_generation && m_owner.setupGeneration() == m_generation
            && m_owner.ownsSetupDirectory(m_root) && QFileInfo(m_root).canonicalFilePath() == m_root
            && ::lstat(QFile::encodeName(m_root).constData(), &info) == 0
            && info.st_uid == ::geteuid() && !(info.st_mode & 0077);
    }

    bool valid(const Selection &data, const Selection &media, const QString &expected = {}) const
    {
        const bool paths = expected.isEmpty() ? !recoveryPathsOverlap(data.candidate.path, media.candidate.path)
            : data.candidate.path == expected && media.candidate.path == expected + "/avnotes"
                && data.deviceId == media.deviceId && data.candidate.device == media.candidate.device;
        return owned() && paths
            && !recoveryPathsOverlap(m_root, data.candidate.path)
            && !recoveryPathsOverlap(m_root, media.candidate.path)
            && (data.deviceId != media.deviceId || data.inode != media.inode)
            && recoverySelectionUnchanged(data, inspectRecoverySelection(data.candidate.path))
            && recoverySelectionUnchanged(media, inspectRecoverySelection(media.candidate.path));
    }

    static QJsonObject location(const Selection &item)
    {
        return {{"path", item.candidate.path}, {"device", QString::fromLatin1(item.candidate.device.toBase64())},
                {"dev", QString::number(item.deviceId)}, {"ino", QString::number(item.inode)}};
    }

    static QByteArray record(const QString &id, const Selection &data, const Selection &media,
                             bool completed, bool derived = false)
    {
        return QJsonDocument(QJsonObject{{"id", id}, {"file", QString::fromLatin1(config)},
            {"mode", derived ? "fresh-defaults" : "separate"},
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

    bool matches(const QString &id, const Selection &data, const Selection &media, bool derived) const
    {
        return matchesFile(path(config), id, data, media, derived, {});
    }

    static bool matchesFile(const QString &file, const QString &id, const Selection &data,
                            const Selection &media, bool derived, const QString &generation)
    {
        if (!privateFile(file))
            return false;
        QSettings settings(file, QSettings::IniFormat);
        settings.setFallbacksEnabled(false);
        return settings.value("setup/id").toString() == id
            && (generation.isEmpty() || settings.value("setup/generation").toString() == generation)
            && settings.value("storage/data").toString() == data.candidate.path
            && settings.value("storage/dataDevice").toByteArray() == data.candidate.device
            && (derived ? !settings.contains("storage/media") && !settings.contains("storage/mediaDevice")
                        : settings.value("storage/media").toString() == media.candidate.path
                            && settings.value("storage/mediaDevice").toByteArray() == media.candidate.device)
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
    static bool publish(int dir, const QByteArray &bytes, bool replacePending, const QByteArray &newName = {},
                        const std::function<bool()> &linked = {})
    {
        const int fd = ::openat(dir, ".", O_TMPFILE | O_RDWR | O_CLOEXEC, 0600);
        if (fd < 0)
            return false;
        const auto closeFile = qScopeGuard([fd] { ::close(fd); });
        if (::write(fd, bytes.constData(), bytes.size()) != bytes.size() || ::fsync(fd))
            return false;
        const auto source = QByteArray("/proc/self/fd/") + QByteArray::number(fd);
        const auto name = replacePending ? "setup-v1.next" : newName.isEmpty() ? state : newName.constData();
        if (::linkat(AT_FDCWD, source.constData(), dir, name, AT_SYMLINK_FOLLOW))
            return false;
        return !replacePending || ((!linked || linked()) && ::renameat(dir, name, dir, state) == 0);
    }
};
