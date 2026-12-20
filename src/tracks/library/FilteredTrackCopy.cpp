#include <OsmAndCore/QtExtensions.h>

#include <OsmAndCore/GpxDocument.h>
#include "FilteredTrackCopy.h"
#include "GpxTrackLoader.h"
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSet>
#include <QTemporaryFile>

#include <algorithm>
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
    auto filtered = TrackFilter::apply(source, options);
    if (filtered.retainedPoints == 0) {
        outcome.error = Error::NoMatchingPoints;
        return outcome;
    }

    static const QString osmandPrefix = QStringLiteral("osmand");
    const QSet<QString> filterTags{
        QStringLiteral("smoothing_threshold"), QStringLiteral("min_filter_speed"),
        QStringLiteral("max_filter_speed"), QStringLiteral("min_filter_altitude"),
        QStringLiteral("max_filter_altitude"), QStringLiteral("max_filter_hdop")
    };
    auto &extensions = filtered.document->extensions;
    extensions.erase(std::remove_if(extensions.begin(), extensions.end(), [&filterTags](const auto &extension) {
        return filterTags.contains(extension->name) && extension->prefix == osmandPrefix;
    }), extensions.end());

    QMap<QString, QString> filterExtensions{
        {QStringLiteral("smoothing_threshold"), QString::number(options.smoothingMeters)}
    };
    const auto addRange = [&filterExtensions](const QString &minimumTag, const QString &maximumTag,
                                               const std::optional<TrackFilter::Range> &range) {
        if (range) {
            filterExtensions.insert(minimumTag, QString::number(range->minimum, 'g', 17));
            filterExtensions.insert(maximumTag, QString::number(range->maximum, 'g', 17));
        }
    };
    addRange(QStringLiteral("min_filter_speed"), QStringLiteral("max_filter_speed"), options.speed);
    addRange(QStringLiteral("min_filter_altitude"), QStringLiteral("max_filter_altitude"), options.altitude);
    if (options.maximumHdop)
        filterExtensions.insert(QStringLiteral("max_filter_hdop"), QString::number(*options.maximumHdop, 'g', 17));
    for (auto it = filterExtensions.cbegin(); it != filterExtensions.cend(); ++it) {
        auto extension = std::make_shared<OsmAnd::GpxExtensions::GpxExtension>();
        extension->prefix = osmandPrefix;
        extension->name = it.key();
        extension->value = it.value();
        extensions.append(extension);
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
