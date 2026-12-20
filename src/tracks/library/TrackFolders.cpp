#include <OsmAndCore/QtExtensions.h>

#include "tracks/Tracks.h"
#include "tracks/appearance/TrackPathName.h"
#include "TrackFileCopy.h"

#include <QTemporaryDir>
#include <cstdio>
#include <filesystem>
#include <utility>

#include <QDir>
#include <QFileInfo>
#include <QRegularExpression>
#include <QSet>

#include <algorithm>
#include <limits>

using TrackPathName::childPath;
using TrackPathName::parentFolder;
using TrackPathName::validPathName;
using TrackPathName::trackStem;

QStringList Tracks::folders() const
{
    auto sorted = m_folders;
    sorted.sort(Qt::CaseInsensitive);
    return sorted;
}

int Tracks::countInFolder(const QString &folder) const
{
    const auto prefix = folder + u'/';
    return folder.isEmpty() ? rowCount() : std::count_if(m_tracks.cbegin(), m_tracks.cend(), [&prefix](const Track &track) {
        return track.file.startsWith(prefix);
    });
}

QStringList Tracks::filesInFolders(const QStringList &folders) const
{
    if (folders.isEmpty())
        return {};
    QStringList files;
    const bool all = folders.contains(QString());
    if (folders.size() == 1 || all) {
        const auto prefix = folders.first() + u'/';
        for (const auto &track : m_tracks) {
            if (all || track.file.startsWith(prefix))
                files.append(track.file);
        }
        return files;
    }

    const QSet<QString> selected(folders.cbegin(), folders.cend());
    for (const auto &track : m_tracks) {
        // Walk only this path's ancestors, retaining model order and one
        // result per row even when both parent and child are selected.
        for (auto slash = track.file.indexOf(u'/'); slash >= 0; slash = track.file.indexOf(u'/', slash + 1)) {
            if (selected.contains(track.file.left(slash))) {
                files.append(track.file);
                break;
            }
        }
    }
    return files;
}

bool Tracks::hasMoveConflict(const QString &fileName, const QString &destination) const
{
    const auto candidate = childPath(destination, QFileInfo(fileName).fileName());
    if (candidate == fileName || folderPath(destination).isEmpty())
        return false;
    const QFileInfo target(QDir(m_directory).filePath(candidate));
    return target.exists() || target.isSymLink();
}

bool Tracks::moveTrack(const QString &fileName, const QString &destination, MoveConflict conflict)
{
    const int row = rowForFile(fileName);
    if (row < 0 || folderPath(destination).isEmpty()) {
        setError(tr("Choose an existing track and destination folder."));
        return false;
    }
    const QFileInfo source(fileName);
    auto candidate = childPath(destination, source.fileName());
    if (conflict == DuplicateTrack && hasMoveConflict(fileName, destination)) {
        static const QRegularExpression copySuffix(QStringLiteral(R"( \((\d+)\)$)"));
        auto stem = source.completeBaseName();
        const auto suffix = copySuffix.match(stem);
        unsigned long long copyNumber = 1;
        if (suffix.hasMatch()) {
            bool parsed = false;
            const auto number = suffix.capturedView(1).toULongLong(&parsed);
            if (parsed && number < std::numeric_limits<unsigned long long>::max()) {
                copyNumber = number;
                stem.truncate(suffix.capturedStart());
            }
        }
        const QDir root(m_directory);
        do {
            if (copyNumber == std::numeric_limits<unsigned long long>::max()) {
                setError(tr("Could not find an unused track name."));
                return false;
            }
            const auto duplicate = QStringLiteral("%1 (%2).%3").arg(stem).arg(++copyNumber).arg(source.suffix());
            candidate = childPath(destination, duplicate);
        } while (QFileInfo::exists(root.filePath(candidate)) || QFileInfo(root.filePath(candidate)).isSymLink());
    }
    return relocateTrack(row, candidate, conflict == ReplaceTrack);
}

QString Tracks::folderPath(const QString &folder) const
{
    QDir current(m_directory);
    if (QFileInfo(current.absolutePath()).isSymLink())
        return {};
    if (!folder.isEmpty()) {
        for (const auto &name : folder.split(u'/')) {
            const QFileInfo child(current.filePath(name));
            if (!validPathName(name) || child.isSymLink() || !child.isDir() || !current.cd(name))
                return {};
        }
    }
    return current.absolutePath();
}

QString Tracks::managedFilePath(const QString &fileName) const
{
    const auto parent = folderPath(parentFolder(fileName));
    if (parent.isEmpty() || fileName.isEmpty())
        return {};
    const QFileInfo file(QDir(parent).filePath(QFileInfo(fileName).fileName()));
    return file.isFile() && !file.isSymLink() ? file.absoluteFilePath() : QString();
}

bool Tracks::createFolder(const QString &parent, const QString &name)
{
    const auto path = folderPath(parent);
    const auto trimmed = name.trimmed();
    if (path.isEmpty() || !validPathName(trimmed)) {
        setError(tr("Enter a valid track folder name."));
        return false;
    }
    if (!QDir().mkpath(path) || !QDir(path).mkdir(trimmed)) {
        setError(tr("Could not create the folder. The name may already be in use."));
        return false;
    }
    m_folders.append(childPath(parent, trimmed));
    setError({});
    emit foldersChanged();
    return true;
}

bool Tracks::ensureFolder(const QString &folder, QStringList &created)
{
    if (folder.isEmpty())
        return true;
    const auto parts = folder.split(u'/');
    if (std::any_of(parts.cbegin(), parts.cend(), [](const QString &name) { return !validPathName(name); })) {
        setError(tr("The backup contains an invalid track folder name."));
        return false;
    }
    QString parent;
    for (const auto &name : parts) {
        const auto child = childPath(parent, name);
        if (folderPath(child).isEmpty()) {
            const auto path = folderPath(parent);
            if (path.isEmpty() || !QDir().mkpath(path) || !QDir(path).mkdir(name)) {
                setError(tr("Could not create the backup's track folder."));
                return false;
            }
            m_folders.append(child);
            created.append(child);
            emit foldersChanged();
        }
        parent = child;
    }
    return true;
}

bool Tracks::removeEmptyFolder(const QString &folder)
{
    if (folder.isEmpty() || folderPath(folder).isEmpty() || !QDir(m_directory).rmdir(folder))
        return false;
    m_folders.removeAll(folder);
    emit foldersChanged();
    return true;
}

QString Tracks::renameTrack(int row, const QString &name)
{
    if (row < 0 || row >= rowCount())
        return {};
    const auto stem = trackStem(name);
    if (stem.isEmpty()) {
        setError(tr("Enter a valid track name."));
        return {};
    }

    const auto file = childPath(parentFolder(m_tracks.at(row).file), stem + QStringLiteral(".gpx"));
    return relocateTrack(row, file) ? stem : QString();
}

bool Tracks::relocateTrack(int row, const QString &file, bool replace)
{
    auto &track = m_tracks[row];
    if (track.file == file) {
        setError({});
        return true;
    }
    const QDir folder(m_directory);
    const auto source = managedFilePath(track.file);
    if (source.isEmpty() || folderPath(parentFolder(file)).isEmpty()) {
        setError(tr("The saved GPX track is no longer available."));
        return false;
    }
    const QFileInfo target(folder.filePath(file));
    const bool replacing = target.exists() && replace && target.isFile() && !target.isSymLink();
    if (!replacing && (target.exists() || target.isSymLink())) {
        setError(tr("A track with that name already exists."));
        return false;
    }

    std::optional<QTemporaryDir> replacementBackup;
    QString backup;
    const int replacedRow = replacing ? rowForFile(file) : -1;
    if (replacing) {
        replacementBackup.emplace(target.dir().filePath(QStringLiteral(".osmlin-replace-XXXXXX")));
        backup = replacementBackup->filePath(target.fileName());
        std::error_code error;
        if (replacementBackup->isValid())
            std::filesystem::create_hard_link(QFile::encodeName(target.absoluteFilePath()).constData(),
                                              QFile::encodeName(backup).constData(), error);
        if (!replacementBackup->isValid() || (error && !TrackFileCopy::publish(target.absoluteFilePath(), backup))) {
            setError(tr("Could not preserve the track being replaced."));
            return false;
        }
    }
    const auto targetPath = target.absoluteFilePath();
    const bool moved = replacing
        ? std::rename(QFile::encodeName(source).constData(), QFile::encodeName(targetPath).constData()) == 0
        : QFile::rename(source, targetPath);
    if (!moved) {
        setError(tr("Could not move the GPX track."));
        return false;
    }

    const QUuid replacedIdentity = replacedRow >= 0 ? m_tracks.at(replacedRow).identity : QUuid();
    if (replacedRow >= 0)
        m_tracks[replacedRow].identity = QUuid();
    const auto oldFile = std::exchange(track.file, file);
    m_rowsByFile.reset();
    track.name = target.completeBaseName();
    if (!replacing && track.shown && track.appearance.isEmpty() && track.splitOverride.isEmpty()
        && track.gpsFilter.isEmpty() && !track.joinSegments)
        setError({});
    else {
        saveSettings(replacedRow);
        if (!m_error.isEmpty()) {
            const bool restoredSource = QFile::rename(targetPath, source);
            if (restoredSource) {
                track.file = oldFile;
                m_rowsByFile.reset();
                track.name = QFileInfo(source).completeBaseName();
                if (!replacing || QFile::rename(backup, targetPath)) {
                    if (replacedRow >= 0)
                        m_tracks[replacedRow].identity = replacedIdentity;
                    return false;
                }
            }
            if (replacing) {
                replacementBackup->setAutoRemove(false);
                setError(tr("Could not save track settings. The previous track is preserved at %1.").arg(backup));
                if (restoredSource) {
                    if (replacedRow >= 0)
                        removeEntry(replacedRow);
                    emit visibilityChanged();
                    return false;
                }
            }
        }
    }
    if (replacedRow >= 0)
        removeEntry(replacedRow);
    const auto movedIndex = index(rowForFile(file));
    if (movedIndex.isValid())
        emit dataChanged(movedIndex, movedIndex);
    emit tracksRelocated({{oldFile, file}});
    if (replacing)
        emit visibilityChanged();
    return true;
}
