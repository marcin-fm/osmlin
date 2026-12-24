#include <OsmAndCore/QtExtensions.h>

#include "tracks/Tracks.h"

#include <QDir>
#include <QFileInfo>
#include <QPointer>
#include <QSet>
#include <QSettings>

QString Tracks::QuickActionVisibility::selectionPath() const
{
    return QDir(m_tracks.m_directory).filePath(QStringLiteral("selection.ini"));
}

void Tracks::QuickActionVisibility::relocate(const QMap<QString, QString> &paths)
{
    QSettings settings(selectionPath(), QSettings::IniFormat);
    auto backup = settings.value(QStringLiteral("quickActionBackup")).toStringList();
    for (auto &file : backup)
        file = paths.value(file, file);
    if (settings.contains(QStringLiteral("quickActionBackup")))
        settings.setValue(QStringLiteral("quickActionBackup"), backup);
}

void Tracks::QuickActionVisibility::remove(const QString &file)
{
    QSettings settings(selectionPath(), QSettings::IniFormat);
    auto backup = settings.value(QStringLiteral("quickActionBackup")).toStringList();
    if (backup.removeAll(file))
        settings.setValue(QStringLiteral("quickActionBackup"), backup);
}

bool Tracks::QuickActionVisibility::toggle()
{
    QSettings settings(selectionPath(), QSettings::IniFormat);
    const auto operations = m_tracks.m_visibilityOperations;
    const auto shown = m_tracks.shownFiles();
    if (!shown.isEmpty()) {
        const auto previous = settings.value(QStringLiteral("quickActionBackup"));
        const bool hadPrevious = settings.contains(QStringLiteral("quickActionBackup"));
        const auto previousHidden = settings.value(QStringLiteral("hidden"));
        const bool hadHidden = settings.contains(QStringLiteral("hidden"));
        settings.setValue(QStringLiteral("quickActionBackup"), shown);
        settings.sync();
        if (settings.status() != QSettings::NoError) {
            m_tracks.setError(m_tracks.tr("Could not save track settings."));
            return false;
        }
        QString error;
        if (m_tracks.setShownFilesWithCommit({}, [operations] { ++operations->successfulHides; }, &error))
            return true;
        if (hadPrevious)
            settings.setValue(QStringLiteral("quickActionBackup"), previous);
        else
            settings.remove(QStringLiteral("quickActionBackup"));
        if (hadHidden)
            settings.setValue(QStringLiteral("hidden"), previousHidden);
        else
            settings.remove(QStringLiteral("hidden"));
        // The failed setter shares QSettings' pending cache, and its status
        // remains failed. Try the rollback using a new instance.
        QSettings rollback(selectionPath(), QSettings::IniFormat);
        rollback.sync();
        // A failed rollback is reported as the original save failure; it is
        // not a guarantee that the settings on disk were restored.
        // No access to this or m_tracks after observers receive the error.
        m_tracks.setError(error);
        return false;
    }

    const auto hidesAtStart = operations->successfulHides;
    QStringList restored;
    for (const auto &file : settings.value(QStringLiteral("quickActionBackup")).toStringList()) {
        if (m_tracks.rowForFile(file) >= 0
            && QFileInfo(QDir(m_tracks.m_directory).filePath(file)).isFile())
            restored.append(file);
    }
    if (!m_tracks.setShownFiles(restored))
        return false;
    if (operations->successfulHides != hidesAtStart)
        return true;
    settings.remove(QStringLiteral("quickActionBackup"));
    settings.sync();
    return settings.status() == QSettings::NoError;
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
    return m_quickActionVisibility->toggle();
}

bool Tracks::setShownFiles(const QStringList &files)
{
    return setShownFilesWithCommit(files, {});
}

bool Tracks::setShownFilesWithCommit(const QStringList &files, const std::function<void()> &committed,
                                     QString *deferredError)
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
        const auto error = tr("Some of the selected tracks are no longer available.");
        if (deferredError)
            *deferredError = error;
        else
            setError(error);
        return false;
    }
    if (changedRows.isEmpty()) {
        setError({});
        return true;
    }
    QSettings selection(QDir(m_directory).filePath(QStringLiteral("selection.ini")), QSettings::IniFormat);
    retainBackupPaths(selection, QStringLiteral("hidden"), absentBackupTracks(), hidden);
    selection.setValue(QStringLiteral("hidden"), hidden);
    selection.sync();
    if (selection.status() != QSettings::NoError) {
        const auto error = tr("Could not save track settings.");
        if (deferredError)
            *deferredError = error;
        else
            setError(error);
        return false;
    }
    for (const auto row : changedRows)
        m_tracks[row].shown = !m_tracks.at(row).shown;
    if (committed)
        committed();
    const QPointer<Tracks> alive(this);
    emit dataChanged(index(changedRows.first()), index(changedRows.last()), {Shown});
    if (!alive)
        return true;
    emit visibilityChanged();
    if (!alive)
        return true;
    setError({});
    return true;
}
