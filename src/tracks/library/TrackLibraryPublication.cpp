#include <OsmAndCore/QtExtensions.h>

#include "TrackLibraryPublication.h"
#include "GpxTrackLoader.h"
#include "TrackFileCopy.h"
#include "tracks/KmlImport.h"
#include "tracks/appearance/TrackPathName.h"
#include "tracks/export/TrackExport.h"

#include <OsmAndCore/GpxDocument.h>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>

#include <optional>
#include <utility>

TrackLibraryPublication::ImportResult TrackLibraryPublication::importFile(
    const Tracks &tracks, const QUrl &file, const QString &destination, qint64 sourceTime)
{
    ImportResult result;
    const auto source = file.toLocalFile();
    const auto suffix = QFileInfo(source).suffix().toLower();
    const bool convert = suffix == u"kml" || suffix == u"kmz";
    std::optional<QTemporaryDir> converted;
    auto input = source;
    if (convert) {
        const auto document = KmlImport::load(source);
        converted.emplace();
        if (!document || !converted->isValid()) {
            result.error = Tracks::tr("Could not import the KML or KMZ file.");
            return result;
        }
        input = converted->filePath(QFileInfo(source).completeBaseName() + QStringLiteral(".gpx"));
        if (!document->saveTo(input, QStringLiteral("osmlin"))) {
            result.error = Tracks::tr("Could not import the KML or KMZ file.");
            return result;
        }
    }
    auto track = GpxTrackLoader::load(input);
    if (!Tracks::hasContent(track)) {
        result.error = Tracks::tr("The GPX file contains no valid waypoints or track geometry.");
        return result;
    }
    const auto path = tracks.folderPath(destination);
    if (path.isEmpty() || !QDir().mkpath(path)) {
        result.error = Tracks::tr("Could not create the tracks directory.");
        return result;
    }
    const QDir folder(path);
    const auto base = QFileInfo(track.file).completeBaseName();
    track.file = base + QStringLiteral(".gpx");
    for (int copy = 2; folder.exists(track.file) || QFileInfo(folder.filePath(track.file)).isSymLink(); ++copy)
        track.file = QStringLiteral("%1 (%2).gpx").arg(base).arg(copy);

    if (!TrackFileCopy::publish(input, folder.filePath(track.file))) {
        result.error = Tracks::tr("Could not copy the GPX file into the tracks directory.");
        return result;
    }

    if (sourceTime > 0) {
        QFile restored(folder.filePath(track.file));
        result.timeAttempted = true;
        result.timeSaved = restored.open(QIODevice::ReadOnly)
            && restored.setFileTime(QDateTime::fromMSecsSinceEpoch(sourceTime), QFileDevice::FileModificationTime);
    }
    track.name = QFileInfo(track.file).completeBaseName();
    track.modified = QFileInfo(folder.filePath(track.file)).lastModified().toMSecsSinceEpoch();
    track.file = TrackPathName::childPath(destination, track.file);
    result.track = std::move(track);
    return result;
}

QString TrackLibraryPublication::exportFile(const Tracks &tracks, const QString &fileName,
                                            const QUrl &destination, bool basicAppearanceInMetadata)
{
    const int row = tracks.rowForFile(fileName);
    if (row < 0 || !destination.isLocalFile())
        return Tracks::tr("Choose a saved track and a local file.");
    const auto &track = tracks.m_tracks.at(row);
    const auto source = tracks.managedFilePath(track.file);
    const auto target = destination.toLocalFile();
    const auto canonicalTarget = QFileInfo(target).canonicalFilePath();
    if (!canonicalTarget.isEmpty() && canonicalTarget == QFileInfo(source).canonicalFilePath())
        return Tracks::tr("Choose a different file for the exported track.");
    const auto overrides = TrackExport::overrides(track.appearance, track.importedAppearance,
                                                  basicAppearanceInMetadata);
    const bool exported = !source.isEmpty()
        && (overrides.isEmpty() && track.splitOverride.isEmpty()
            ? TrackFileCopy::publish(source, target)
            : TrackExport::writeStyledGpx(source, target, overrides, track.splitOverride));
    if (!exported)
        return Tracks::tr("Could not export the GPX track.");
    return {};
}
