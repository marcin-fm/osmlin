#include <OsmAndCore/QtExtensions.h>

#include "tracks/Tracks.h"
#include "tracks/appearance/TrackPathName.h"

#include <QDir>
#include <QFileInfo>

#include <algorithm>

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
    QStringList prefixes;
    for (const auto &folder : folders)
        prefixes.append(folder.isEmpty() ? QString() : folder + u'/');

    QStringList files;
    for (const auto &track : m_tracks) {
        const auto includesTrack = [&track](const QString &prefix) {
            return prefix.isEmpty() || track.file.startsWith(prefix);
        };
        if (std::any_of(prefixes.cbegin(), prefixes.cend(), includesTrack))
            files.append(track.file);
    }
    return files;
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
