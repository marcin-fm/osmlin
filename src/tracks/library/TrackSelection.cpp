#include <OsmAndCore/QtExtensions.h>

#include "tracks/Tracks.h"
#include "TrackFileCopy.h"

#include <QDir>
#include <QFileInfo>
#include <QSettings>
#include <QTemporaryFile>

void Tracks::retainBackupPaths(const QSettings &selection, const QString &key,
                               const QStringList &absent, QStringList &paths)
{
    if (absent.isEmpty())
        return;
    const auto saved = selection.value(key).toStringList();
    const QSet<QString> selected(saved.cbegin(), saved.cend());
    for (const auto &name : absent) {
        if (selected.contains(name))
            paths.append(name);
    }
}

static void retainBackupOptions(const QVariantMap &saved, const QStringList &absent, QVariantMap &options)
{
    for (const auto &name : absent) {
        const auto it = saved.constFind(name);
        if (it != saved.cend())
            options.insert(name, it.value());
    }
}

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

void Tracks::saveSettings(int excludedRow, QString *deferredError)
{
    const auto report = [this, deferredError](const QString &error) {
        if (deferredError)
            *deferredError = error;
        else
            setError(error);
    };
    QStringList hidden;
    QStringList joined;
    QVariantMap appearance;
    QVariantMap splits;
    QVariantMap gpsFilters;
    for (int row = 0; row < rowCount(); ++row) {
        if (row == excludedRow)
            continue;
        const auto &track = m_tracks.at(row);
        if (!track.shown)
            hidden.append(track.file);
        if (track.joinSegments)
            joined.append(track.file);
        if (!track.appearance.isEmpty())
            appearance.insert(track.file, track.appearance);
        if (!track.splitOverride.isEmpty())
            splits.insert(track.file, track.splitOverride);
        if (!track.gpsFilter.isEmpty())
            gpsFilters.insert(track.file, track.gpsFilter);
    }
    const QDir folder(m_directory);
    const auto settingsPath = folder.filePath(QStringLiteral("selection.ini"));
    QTemporaryFile staging(folder.filePath(QStringLiteral(".osmlin-settings-XXXXXX")));
    if (!staging.open()) {
        report(tr("Could not save track settings."));
        return;
    }
    QFile existing(settingsPath);
    if (QFileInfo::exists(settingsPath)) {
        if (!existing.open(QIODevice::ReadOnly)) {
            report(tr("Could not save track settings."));
            return;
        }
        const auto bytes = existing.readAll();
        if (existing.error() != QFileDevice::NoError || staging.write(bytes) != bytes.size() || !staging.flush()) {
            report(tr("Could not save track settings."));
            return;
        }
    }
    const auto stagingPath = staging.fileName();
    staging.close();
    QSettings selection(stagingPath, QSettings::IniFormat);
    // A downloaded track in the offline backup is temporarily absent from this
    // model. Preserve its settings when another track changes in the meantime.
    const auto absent = absentBackupTracks();
    if (!absent.isEmpty()) {
        retainBackupPaths(selection, QStringLiteral("hidden"), absent, hidden);
        retainBackupPaths(selection, QStringLiteral("joinedSegments"), absent, joined);
        retainBackupOptions(selection.value(QStringLiteral("appearance")).toMap(), absent, appearance);
        retainBackupOptions(selection.value(QStringLiteral("splits")).toMap(), absent, splits);
        retainBackupOptions(selection.value(QStringLiteral("gpsFilters")).toMap(), absent, gpsFilters);
    }
    selection.setValue(QStringLiteral("hidden"), hidden);
    selection.setValue(QStringLiteral("appearance"), appearance);
    selection.setValue(QStringLiteral("splits"), splits);
    selection.setValue(QStringLiteral("gpsFilters"), gpsFilters);
    selection.setValue(QStringLiteral("joinedSegments"), joined);
    writeFolderSortSettings(selection);
    selection.sync();
    if (selection.status() != QSettings::NoError || !TrackFileCopy::publish(stagingPath, settingsPath)) {
        report(tr("Could not save track settings."));
        return;
    }
    report({});
}
