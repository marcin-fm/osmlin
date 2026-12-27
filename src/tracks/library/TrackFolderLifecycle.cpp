#include <OsmAndCore/QtExtensions.h>

#include "TrackFolderLifecycle.h"
#include "tracks/appearance/TrackPathName.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QMetaEnum>
#include <QSettings>

#include <algorithm>

#include <fcntl.h>
#include <linux/fs.h>
#include <sys/syscall.h>
#include <unistd.h>
#include <utility>

namespace {
bool renameWithoutReplacement(const QString &source, const QString &destination)
{
    const auto from = QFile::encodeName(source);
    const auto to = QFile::encodeName(destination);
    return syscall(SYS_renameat2, AT_FDCWD, from.constData(), AT_FDCWD, to.constData(),
                   RENAME_NOREPLACE) == 0;
}

}

TrackFolderLifecycle::TrackFolderLifecycle(const QString &directory, QList<Tracks::Track> &tracks,
                                           std::optional<QHash<QString, int>> &rowsByFile,
                                           Dependencies dependencies)
    : m_directory(directory), m_tracks(tracks), m_rowsByFile(rowsByFile), m_dependencies(std::move(dependencies))
{
}

QString TrackFolderLifecycle::path(const QString &folder) const
{
    QDir current(m_directory);
    if (QFileInfo(current.absolutePath()).isSymLink())
        return {};
    if (!folder.isEmpty()) {
        for (const auto &name : folder.split(u'/')) {
            const QFileInfo child(current.filePath(name));
            if (!TrackPathName::validPathName(name) || child.isSymLink() || !child.isDir() || !current.cd(name))
                return {};
        }
    }
    return current.absolutePath();
}

QString TrackFolderLifecycle::managedFilePath(const QString &file) const
{
    const auto parent = path(TrackPathName::parentFolder(file));
    if (parent.isEmpty() || file.isEmpty())
        return {};
    const QFileInfo entry(QDir(parent).filePath(QFileInfo(file).fileName()));
    return entry.isFile() && !entry.isSymLink() ? entry.absoluteFilePath() : QString();
}

QStringList TrackFolderLifecycle::folders() const
{
    auto sorted = m_folders;
    sorted.sort(Qt::CaseInsensitive);
    return sorted;
}

void TrackFolderLifecycle::discover(const std::function<void(const QString &, const QDir &)> &visit)
{
    const QDir root(m_directory);
    QStringList directories{QString()};
    if (!QFileInfo(root.absolutePath()).isSymLink()) {
        for (qsizetype index = 0; index < directories.size(); ++index) {
            const auto relative = directories.at(index);
            const QDir current(root.filePath(relative));
            for (const auto &name : current.entryList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::NoSymLinks)) {
                if (TrackPathName::validPathName(name))
                    directories.append(TrackPathName::childPath(relative, name));
            }
            visit(relative, current);
        }
    }
    m_folders = directories.mid(1);
}

void TrackFolderLifecycle::loadSortSettings(const QSettings &selection)
{
    const auto modes = selection.value(QStringLiteral("folderSortModes")).toMap();
    for (auto it = modes.cbegin(); it != modes.cend(); ++it) {
        const auto mode = Tracks::decodeSortMode(it.value().toByteArray(), Tracks::SortScope::Tracks);
        if (mode)
            m_sortModes.insert(it.key(), *mode);
    }
}

void TrackFolderLifecycle::writeSortSettings(QSettings &selection) const
{
    QVariantMap modes;
    const auto sortEnum = QMetaEnum::fromType<Tracks::SortMode>();
    for (auto it = m_sortModes.cbegin(); it != m_sortModes.cend(); ++it)
        modes.insert(it.key(), QString::fromLatin1(sortEnum.valueToKey(it.value())));
    selection.setValue(QStringLiteral("folderSortModes"), modes);
}

Tracks::SortMode TrackFolderLifecycle::sortMode(const QString &folder) const
{
    return m_sortModes.value(folder, Tracks::defaultSortMode(folder, Tracks::SortScope::Tracks));
}

bool TrackFolderLifecycle::setSortMode(const QString &folder, Tracks::SortMode mode)
{
    if (path(folder).isEmpty() || !Tracks::isSortModeAllowed(mode, Tracks::SortScope::Tracks)) {
        m_dependencies.setError(QCoreApplication::translate("Tracks", "Choose an existing track folder and sort order."));
        return false;
    }
    const auto saved = m_sortModes;
    m_sortModes.insert(folder, mode);
    return commitSortModes(saved);
}

bool TrackFolderLifecycle::setSubfolderSortMode(const QString &folder, Tracks::SortMode mode)
{
    if (!Tracks::isSortModeAllowed(mode, Tracks::SortScope::Tracks) || (!folder.isEmpty() && path(folder).isEmpty())) {
        m_dependencies.setError(QCoreApplication::translate("Tracks", "Choose an existing track folder and sort order."));
        return false;
    }
    const auto saved = m_sortModes;
    for (const auto &child : std::as_const(m_folders)) {
        if (folder.isEmpty() || child.startsWith(folder + u'/'))
            m_sortModes.insert(child, mode);
    }
    return commitSortModes(saved);
}

bool TrackFolderLifecycle::commitSortModes(const QMap<QString, Tracks::SortMode> &saved)
{
    const auto error = m_dependencies.saveSortSettings();
    const bool savedSettings = error.isEmpty();
    if (!savedSettings)
        m_sortModes = saved;
    // Error observers may reenter or destroy the owner. Finish the transaction
    // first and keep the callback alive independently of this object.
    const auto finish = m_dependencies.finishSortSettings;
    finish(error);
    return savedSettings;
}

bool TrackFolderLifecycle::create(const QString &parent, const QString &name)
{
    const auto folderPath = path(parent);
    const auto trimmed = name.trimmed();
    if (folderPath.isEmpty() || !TrackPathName::validPathName(trimmed)) {
        m_dependencies.setError(QCoreApplication::translate("Tracks", "Enter a valid track folder name."));
        return false;
    }
    if (!QDir().mkpath(folderPath) || !QDir(folderPath).mkdir(trimmed)) {
        m_dependencies.setError(QCoreApplication::translate("Tracks", "Could not create the folder. The name may already be in use."));
        return false;
    }
    m_folders.append(TrackPathName::childPath(parent, trimmed));
    m_dependencies.setError({});
    m_dependencies.publishFolders();
    return true;
}

bool TrackFolderLifecycle::ensure(const QString &folder, QStringList &created)
{
    if (folder.isEmpty())
        return true;
    const auto parts = folder.split(u'/');
    if (std::any_of(parts.cbegin(), parts.cend(), [](const QString &name) { return !TrackPathName::validPathName(name); })) {
        m_dependencies.setError(QCoreApplication::translate("Tracks", "The backup contains an invalid track folder name."));
        return false;
    }
    QString parent;
    for (const auto &name : parts) {
        const auto child = TrackPathName::childPath(parent, name);
        if (path(child).isEmpty()) {
            const auto parentPath = path(parent);
            if (parentPath.isEmpty() || !QDir().mkpath(parentPath) || !QDir(parentPath).mkdir(name)) {
                m_dependencies.setError(QCoreApplication::translate("Tracks", "Could not create the backup's track folder."));
                return false;
            }
            m_folders.append(child);
            created.append(child);
            m_dependencies.publishFolders();
        }
        parent = child;
    }
    return true;
}

bool TrackFolderLifecycle::removeEmpty(const QString &folder)
{
    if (folder.isEmpty() || path(folder).isEmpty() || !QDir(m_directory).rmdir(folder))
        return false;
    m_folders.removeAll(folder);
    m_dependencies.publishFolders();
    return true;
}

bool TrackFolderLifecycle::rename(const QString &folder, const QString &name)
{
    return relocate(folder, TrackPathName::parentFolder(folder), name.trimmed());
}

bool TrackFolderLifecycle::move(const QString &folder, const QString &destination)
{
    return relocate(folder, destination, folder.section(u'/', -1));
}

bool TrackFolderLifecycle::relocate(const QString &folder, const QString &parent, const QString &name)
{
    const auto folderPath = path(folder);
    const auto parentPath = path(parent);
    const auto oldPrefix = folder + u'/';
    if (folder.isEmpty() || folderPath.isEmpty() || parentPath.isEmpty() || !TrackPathName::validPathName(name)
        || parent == folder || parent.startsWith(oldPrefix)) {
        m_dependencies.setError(QCoreApplication::translate("Tracks", "Choose a valid name and a destination outside this folder."));
        return false;
    }
    const auto replacement = TrackPathName::childPath(parent, name);
    if (replacement == folder) {
        m_dependencies.setError({});
        return true;
    }
    const auto targetPath = QDir(parentPath).filePath(name);
    if (!renameWithoutReplacement(folderPath, targetPath)) {
        m_dependencies.setError(QCoreApplication::translate("Tracks", "Could not move the folder. The destination name may already be in use."));
        return false;
    }

    const auto previousModes = m_sortModes;
    const auto newPrefix = replacement + u'/';
    const auto belongsTo = [](const QString &entry, const QString &root, const QString &prefix) {
        return entry == root || entry.startsWith(prefix);
    };
    const auto relocate = [](const QString &entry, const QString &from, const QString &to) {
        return to + entry.mid(from.size());
    };
    for (auto &entry : m_folders) {
        if (belongsTo(entry, folder, oldPrefix))
            entry = relocate(entry, folder, replacement);
    }
    for (const auto &entry : m_sortModes.keys()) {
        if (belongsTo(entry, folder, oldPrefix))
            m_sortModes.insert(relocate(entry, folder, replacement), m_sortModes.take(entry));
    }
    QMap<QString, QString> renamed;
    for (auto &track : m_tracks) {
        if (track.file.startsWith(oldPrefix)) {
            const auto oldFile = std::exchange(track.file, relocate(track.file, folder, replacement));
            renamed.insert(oldFile, track.file);
        }
    }
    m_rowsByFile.reset();
    m_dependencies.saveSettings();
    const bool settingsSaved = m_dependencies.error().isEmpty();
    if (!settingsSaved && renameWithoutReplacement(targetPath, folderPath)) {
        for (auto &entry : m_folders) {
            if (belongsTo(entry, replacement, newPrefix))
                entry = relocate(entry, replacement, folder);
        }
        m_sortModes = previousModes;
        for (auto &track : m_tracks) {
            if (track.file.startsWith(newPrefix))
                track.file = relocate(track.file, replacement, folder);
        }
        m_rowsByFile.reset();
        return false;
    }
    // On rollback failure, publish the actual filesystem state as on success.
    if (!renamed.isEmpty())
        m_dependencies.publishRelocation(renamed);
    m_dependencies.publishFolders();
    m_dependencies.publishSortMode();
    return settingsSaved;
}

bool TrackFolderLifecycle::remove(const QString &folder)
{
    const auto folderPath = path(folder);
    if (folder.isEmpty() || folderPath.isEmpty()) {
        m_dependencies.setError(QCoreApplication::translate("Tracks", "Choose an existing track folder."));
        return false;
    }
    const bool removed = QDir(folderPath).removeRecursively();
    const auto prefix = folder + u'/';
    bool tracksRemoved = false;
    for (int row = m_tracks.size() - 1; row >= 0; --row) {
        const auto &file = m_tracks.at(row).file;
        if (file.startsWith(prefix) && managedFilePath(file).isEmpty()) {
            m_dependencies.removeEntry(row);
            tracksRemoved = true;
        }
    }
    m_folders.removeIf([&](const QString &entry) {
        if ((entry == folder || entry.startsWith(prefix)) && path(entry).isEmpty()) {
            m_sortModes.remove(entry);
            return true;
        }
        return false;
    });
    // Saving must return its own result before error observers can reenter.
    // Copy callbacks before the first notification: it may destroy the owner.
    const auto dependencies = m_dependencies;
    const auto saveError = dependencies.saveSortSettings();
    const bool settingsSaved = saveError.isEmpty();
    const bool result = removed && settingsSaved;
    dependencies.setError(saveError);
    if (!dependencies.ownerAlive())
        return result;
    if (!removed) {
        dependencies.setError(QCoreApplication::translate("Tracks", "Some files could not be deleted from the track folder."));
        if (!dependencies.ownerAlive())
            return result;
    }
    if (tracksRemoved) {
        dependencies.publishVisibility();
        if (!dependencies.ownerAlive())
            return result;
    }
    dependencies.publishFolders();
    return result;
}
