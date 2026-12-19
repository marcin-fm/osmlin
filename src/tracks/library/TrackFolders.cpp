#include <OsmAndCore/QtExtensions.h>

#include "tracks/Tracks.h"
#include "tracks/appearance/TrackPathName.h"

#include <QDir>
#include <QFileInfo>
#include <QRegularExpression>
#include <QSet>

#include <algorithm>
#include <limits>

using TrackPathName::childPath;
using TrackPathName::parentFolder;
using TrackPathName::validPathName;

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
