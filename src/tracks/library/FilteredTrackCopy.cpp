#include <OsmAndCore/QtExtensions.h>

#include <OsmAndCore/GpxDocument.h>
#include "FilteredTrackCopy.h"
#include "GpxTrackLoader.h"
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryFile>

#include <memory>

#include <fcntl.h>
#include <linux/fs.h>
#include <sys/syscall.h>
#include <unistd.h>

namespace
{
bool renameWithoutReplacement(const QString &source, const QString &destination)
{
    const auto from = QFile::encodeName(source);
    const auto to = QFile::encodeName(destination);
    return syscall(SYS_renameat2, AT_FDCWD, from.constData(), AT_FDCWD, to.constData(),
                   RENAME_NOREPLACE) == 0;
}

bool destinationExists(const QString &path)
{
    const QFileInfo target(path);
    return target.exists() || target.isSymLink();
}

}

FilteredTrackCopy::Result FilteredTrackCopy::publish(const OsmAnd::GpxDocument &source,
                                                       const TrackFilter::Options &options,
                                                       const QString &destination,
                                                       const std::function<bool()> &destinationIsValid,
                                                       const std::function<void()> &beforePublish)
{
    Result outcome;
    auto filtered = TrackFilter::applyForSavedCopy(source, options);
    if (filtered.retainedPoints == 0) {
        outcome.error = Error::NoMatchingPoints;
        return outcome;
    }

    if (destinationIsValid && !destinationIsValid()) {
        outcome.error = Error::InvalidDestination;
        return outcome;
    }

    if (!QDir().mkpath(QFileInfo(destination).dir().absolutePath())) {
        outcome.error = Error::CouldNotSave;
        return outcome;
    }

    QTemporaryFile staging(QFileInfo(destination).dir().filePath(QStringLiteral(".osmlin-filtered-XXXXXX")));
    if (!staging.open() || !filtered.document->saveTo(staging, destination, QStringLiteral("osmlin"))
        || !staging.flush()) {
        outcome.error = Error::CouldNotSave;
        return outcome;
    }

    outcome.track = GpxTrackLoader::load(staging.fileName());
    if (!Tracks::hasContent(outcome.track)) {
        outcome.error = Error::TooFewPoints;
        return outcome;
    }
    if (beforePublish)
        beforePublish();
    staging.setAutoRemove(false);
    if (!renameWithoutReplacement(staging.fileName(), destination)) {
        QFile::remove(staging.fileName());
        outcome.error = destinationExists(destination) ? Error::DestinationExists : Error::CouldNotSave;
        return outcome;
    }
    return outcome;
}
