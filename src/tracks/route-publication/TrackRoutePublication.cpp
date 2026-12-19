#include <OsmAndCore/QtExtensions.h>

#include "TrackRoutePublication.h"
#include "tracks/appearance/TrackPathName.h"
#include "tracks/library/GpxTrackLoader.h"

#include <OsmAndCore/GpxDocument.h>
#include <QDir>
#include <QFileInfo>
#include <QTemporaryFile>

#include <fcntl.h>
#include <linux/fs.h>
#include <sys/syscall.h>
#include <unistd.h>

namespace {
QString trackStem(const QString &name)
{
    auto stem = name.trimmed();
    if (stem.endsWith(QStringLiteral(".gpx"), Qt::CaseInsensitive))
        stem.chop(4);
    return TrackPathName::validPathName(stem) ? stem : QString();
}

bool renameWithoutReplacement(const QString &source, const QString &destination)
{
    const auto from = QFile::encodeName(source);
    const auto to = QFile::encodeName(destination);
    return syscall(SYS_renameat2, AT_FDCWD, from.constData(), AT_FDCWD, to.constData(),
                   RENAME_NOREPLACE) == 0;
}

using Gpx = OsmAnd::GpxDocument;
}

TrackRoutePublication::Result TrackRoutePublication::publish(
    const OsmAnd::GpxDocument &route, const QString &name, const QString &directory)
{
    Result result;
    const auto stem = trackStem(name);
    if (stem.isEmpty()) {
        result.error = QStringLiteral("invalid-name");
        return result;
    }

    const auto path = QDir(directory).filePath(stem + QStringLiteral(".gpx"));
    const QFileInfo target(path);
    if (target.exists() || target.isSymLink()) {
        result.error = QStringLiteral("collision");
        return result;
    }

    Gpx document;
    document.version = route.version;
    document.creator = route.creator;
    document.attributes = route.attributes;
    document.extensions = route.extensions;
    document.networkRouteKeyTags = route.networkRouteKeyTags;
    document.metadata = route.metadata;
    if (!document.metadata)
        document.metadata = std::make_shared<Gpx::Metadata>();
    document.points = route.points;
    document.pointsGroups = route.pointsGroups;
    document.routes = route.routes;
    for (const auto &source : route.tracks) {
        auto track = std::make_shared<Gpx::Track>();
        track->name = stem;
        track->description = source->description;
        track->attributes = source->attributes;
        track->extensions = source->extensions;
        track->segments = source->segments;
        document.tracks.append(track);
    }
    if (!QDir().mkpath(directory)) {
        result.error = QStringLiteral("directory");
        return result;
    }

    QTemporaryFile staging(QDir(directory).filePath(QStringLiteral(".osmlin-route-XXXXXX")));
    if (!staging.open() || !document.saveTo(staging, path, QStringLiteral("osmlin"))
        || !staging.flush() || GpxTrackLoader::load(staging.fileName()).segments.isEmpty()) {
        result.error = QStringLiteral("write");
        return result;
    }
    if (!renameWithoutReplacement(staging.fileName(), path)) {
        result.error = QStringLiteral("publish");
        return result;
    }

    result.track = GpxTrackLoader::load(path);
    if (result.track.segments.isEmpty()) {
        result.error = QStringLiteral("reload");
        return result;
    }
    return result;
}
