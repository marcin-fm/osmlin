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
#include <fcntl.h>
#include <linux/fs.h>
#include <sys/syscall.h>
#include <unistd.h>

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

bool TrackLibraryPublication::publishNewExport(const QString &target,
                                                const std::function<bool(const QString &)> &write)
{
    // Stage on the destination filesystem. A late arrival must win, even
    // when the export had to rewrite appearance extensions first.
    QTemporaryDir staging(QFileInfo(target).dir().filePath(QStringLiteral(".osmlin-export-XXXXXX")));
    if (!staging.isValid())
        return false;
    const auto path = staging.filePath(QStringLiteral("track.gpx"));
    return write(path) && syscall(SYS_renameat2, AT_FDCWD, QFile::encodeName(path).constData(),
                                  AT_FDCWD, QFile::encodeName(target).constData(), RENAME_NOREPLACE) == 0;
}

QString TrackLibraryPublication::exportFile(const Tracks &tracks, const QString &fileName,
                                            const QUrl &destination, bool basicAppearanceInMetadata)
{
    const int row = tracks.rowForFile(fileName);
    if (row < 0 || !destination.isLocalFile())
        return Tracks::tr("Choose a saved track and a local file.");
    const auto &track = tracks.m_tracks.at(row);
    const auto source = tracks.managedFilePath(track.file);
    const QFileInfo output(destination.toLocalFile());
    const auto root = QDir(tracks.m_directory).canonicalPath();
    const auto parent = output.dir().canonicalPath();
    const auto target = output.exists() || output.isSymLink()
        ? output.canonicalFilePath() : QDir(parent).filePath(output.fileName());
    if (root.isEmpty() || parent.isEmpty() || target.isEmpty() || output.fileName().isEmpty())
        return Tracks::tr("Choose a different file for the exported track.");
    // Export cannot replace a managed file without publishing a new model entry.
    const auto relative = QDir(root).relativeFilePath(target);
    const bool managed = relative != u".." && !relative.startsWith(QLatin1String("../"));
    if (managed && (output.exists() || tracks.rowForFile(relative) >= 0))
        return Tracks::tr("Choose a different file for the exported track.");
    const auto overrides = TrackExport::overrides(track.appearance, track.importedAppearance,
                                                  basicAppearanceInMetadata);
    const auto write = [&](const QString &path) {
        return overrides.isEmpty() && track.splitOverride.isEmpty()
            ? TrackFileCopy::publish(source, path)
            : TrackExport::writeStyledGpx(source, path, overrides, track.splitOverride);
    };
    if (source.isEmpty() || !(managed ? publishNewExport(target, write) : write(target)))
        return Tracks::tr("Could not export the GPX track.");
    return {};
}
