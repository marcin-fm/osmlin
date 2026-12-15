#include <OsmAndCore/QtExtensions.h>

#include "tracks/Tracks.h"

#include <QDir>
#include <QFileInfo>
#include <QSet>
#include <QSettings>

QStringList Tracks::absentBackupTracks() const
{
    const QDir backup(QDir(m_directory).filePath(QStringLiteral("../maps/backup")));
    QStringList absent;
    for (const auto &name : backup.entryList({QStringLiteral("*.gpx")}, QDir::Files)) {
        if (rowForFile(name) < 0)
            absent.append(name);
    }
    return absent;
}

bool Tracks::isShown(int row) const
{
    return row >= 0 && row < rowCount() && m_tracks.at(row).shown;
}

QStringList Tracks::shownFiles() const
{
    QStringList files;
    for (const auto &track : m_tracks) {
        if (track.shown)
            files.append(track.file);
    }
    return files;
}

bool Tracks::setShown(int row, bool shown)
{
    if (row < 0 || row >= rowCount())
        return false;
    auto files = shownFiles();
    const auto &file = m_tracks.at(row).file;
    if (shown && !m_tracks.at(row).shown)
        files.append(file);
    if (!shown)
        files.removeOne(file);
    return setShownFiles(files);
}

bool Tracks::showFiles(const QStringList &files)
{
    return setShownFiles(shownFiles() + files);
}

bool Tracks::toggleAllShown()
{
    QSettings selection(QDir(m_directory).filePath(QStringLiteral("selection.ini")), QSettings::IniFormat);
    const auto shown = shownFiles();
    if (!shown.isEmpty()) {
        const auto previous = selection.value(QStringLiteral("quickActionBackup"));
        selection.setValue(QStringLiteral("quickActionBackup"), shown);
        selection.sync();
        if (selection.status() != QSettings::NoError) {
            setError(tr("Could not save track settings."));
            return false;
        }
        if (setShownFiles({}))
            return true;
        if (previous.isValid())
            selection.setValue(QStringLiteral("quickActionBackup"), previous);
        else
            selection.remove(QStringLiteral("quickActionBackup"));
        selection.sync();
        return false;
    }
    QStringList restored;
    for (const auto &file : selection.value(QStringLiteral("quickActionBackup")).toStringList()) {
        if (rowForFile(file) >= 0 && QFileInfo(QDir(m_directory).filePath(file)).isFile())
            restored.append(file);
    }
    if (!setShownFiles(restored))
        return false;
    selection.remove(QStringLiteral("quickActionBackup"));
    selection.sync();
    return selection.status() == QSettings::NoError;
}

bool Tracks::setShownFiles(const QStringList &files)
{
    auto requested = QSet<QString>(files.cbegin(), files.cend());
    QStringList hidden;
    QList<int> changedRows;
    for (int row = 0; row < rowCount(); ++row) {
        const auto &track = m_tracks.at(row);
        const bool shown = requested.remove(track.file);
        if (!shown)
            hidden.append(track.file);
        if (track.shown != shown)
            changedRows.append(row);
    }
    if (!requested.isEmpty()) {
        setError(tr("Some of the selected tracks are no longer available."));
        return false;
    }
    if (changedRows.isEmpty()) {
        setError({});
        return true;
    }
    QSettings selection(QDir(m_directory).filePath(QStringLiteral("selection.ini")), QSettings::IniFormat);
    const auto oldHidden = selection.value(QStringLiteral("hidden")).toStringList();
    for (const auto &name : absentBackupTracks()) {
        if (oldHidden.contains(name))
            hidden.append(name);
    }
    selection.setValue(QStringLiteral("hidden"), hidden);
    selection.sync();
    if (selection.status() != QSettings::NoError) {
        setError(tr("Could not save track settings."));
        return false;
    }
    for (const auto row : changedRows)
        m_tracks[row].shown = !m_tracks.at(row).shown;
    emit dataChanged(index(changedRows.first()), index(changedRows.last()), {Shown});
    emit visibilityChanged();
    setError({});
    return true;
}
