#include <OsmAndCore/QtExtensions.h>

#include "tracks/Tracks.h"
#include "tracks/filter/TrackGpsFilterTransaction.h"
#include "tracks/filter/TrackFilter.h"
#include "tracks/library/FilteredTrackCopy.h"
#include "tracks/appearance/TrackPathName.h"

#include <QDir>
#include <QFileInfo>
#include <optional>
#include <utility>

using TrackPathName::parentFolder;
using TrackPathName::childPath;
using TrackPathName::trackStem;

QVariantMap Tracks::gpsFilterLimits(const QString &fileName) const
{
    const auto source = document(rowForFile(fileName));
    if (!source)
        return {};
    const auto limits = TrackFilter::limits(*source);
    QVariantMap result;
    const auto insert = [&result](const QString &name, const std::optional<TrackFilter::Range> &range) {
        if (range)
            result.insert(name, QVariantList{range->minimum, range->maximum});
    };
    insert(QStringLiteral("speed"), limits.speed);
    insert(QStringLiteral("altitude"), limits.altitude);
    insert(QStringLiteral("hdop"), limits.hdop);
    return result;
}

QVariantMap Tracks::gpsFilterSettings(const QString &fileName) const
{
    const int row = rowForFile(fileName);
    return row < 0 ? QVariantMap{} : m_tracks.at(row).gpsFilter;
}

bool Tracks::setGpsFilterSettings(const QString &fileName, const QVariantMap &options)
{
    return m_gpsFilterTransaction->set(fileName, options);
}

QVariantMap Tracks::previewGpsFilter(const QString &fileName, const QVariantMap &options) const
{
    const auto parsed = TrackFilter::parseOptions(options);
    if (!parsed)
        return {};
    const auto source = document(rowForFile(fileName));
    if (!source)
        return {};
    const auto result = TrackFilter::apply(*source, *parsed);
    return {{QStringLiteral("input"), result.inputPoints}, {QStringLiteral("retained"), result.retainedPoints}};
}

QString Tracks::filteredTrackNameError(const QString &fileName, const QString &name) const
{
    return filteredTrackNameError(fileName, name, parentFolder(fileName));
}

QString Tracks::filteredTrackNameError(const QString &fileName, const QString &name,
                                        const QString &destination) const
{
    const auto stem = trackStem(name);
    if (stem.isEmpty())
        return tr("Enter a valid track name.");
    if (rowForFile(fileName) < 0)
        return tr("Could not read the original GPX track.");
    const auto folder = folderPath(destination);
    if (folder.isEmpty())
        return tr("The destination track folder is unavailable.");
    const QFileInfo target(QDir(folder).filePath(stem + QStringLiteral(".gpx")));
    if (target.exists() || target.isSymLink())
        return tr("A track with that name already exists.");
    return {};
}

bool Tracks::saveFilteredTrack(const QString &fileName, const QString &name, const QVariantMap &options)
{
    return saveFilteredTrack(fileName, name, options, parentFolder(fileName));
}

bool Tracks::saveFilteredTrack(const QString &fileName, const QString &name, const QVariantMap &options,
                               const QString &destination)
{
    const auto parsed = TrackFilter::parseOptions(options);
    if (!parsed) {
        setError(tr("Check the GPS filter limits."));
        return false;
    }
    const auto source = document(rowForFile(fileName));
    if (!source) {
        setError(tr("Could not read the original GPX track."));
        return false;
    }
    const auto stem = trackStem(name);
    if (stem.isEmpty()) {
        setError(tr("Enter a valid track name."));
        return false;
    }

    const auto relative = childPath(destination, stem + QStringLiteral(".gpx"));
    const auto path = QDir(m_directory).filePath(relative);
    QString nameError;
    auto published = FilteredTrackCopy::publish(*source, *parsed, path, [&] {
        nameError = filteredTrackNameError(fileName, name, destination);
        return nameError.isEmpty();
    }, m_filteredCopyPublishTestHook);
    if (published.error != FilteredTrackCopy::Error::None) {
        switch (published.error) {
        case FilteredTrackCopy::Error::NoMatchingPoints:
            setError(tr("No track points match the filter."));
            break;
        case FilteredTrackCopy::Error::TooFewPoints:
            setError(tr("Too few track points remain to save a GPX track."));
            break;
        case FilteredTrackCopy::Error::InvalidDestination:
            setError(nameError);
            break;
        case FilteredTrackCopy::Error::DestinationExists: {
            const auto error = filteredTrackNameError(fileName, name, destination);
            setError(error.isEmpty() ? tr("Could not save the GPX track.") : error);
            break;
        }
        case FilteredTrackCopy::Error::CouldNotSave:
            setError(tr("Could not save the GPX track."));
            break;
        case FilteredTrackCopy::Error::None:
            break;
        }
        return false;
    }
    auto track = std::move(published.track);
    track.file = relative;
    track.name = stem;
    track.shown = false;
    addTrack(std::move(track));
    saveSettings();
    return true;
}
