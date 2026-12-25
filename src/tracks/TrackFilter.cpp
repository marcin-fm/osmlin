#include <OsmAndCore/QtExtensions.h>

#include "TrackFilter.h"

#include <OsmAndCore/GpxDocument.h>
#include <OsmAndCore/Utilities.h>
#include <GeographicLib/Geodesic.hpp>
#include <QSet>

#include <algorithm>
#include <cmath>

namespace
{
using Gpx = OsmAnd::GpxDocument;
using TrackFilter::Range;

struct Sample
{
    double distance;
    double speed;
    double altitude;
    double hdop;
};

class Analysis
{
public:
    Sample sample(const Gpx::WptPt &point, const Gpx::WptPt *previous)
    {
        double speed = static_cast<float>(point.speed);
        m_hasMeasuredSpeed |= speed > 0;
        double distance = 0;
        if (previous) {
            distance = OsmAnd::Utilities::distance(previous->position, point.position);
            if (!std::isfinite(distance))
                distance = 0;
            // Android WptPt.time uses zero for a missing timestamp and clamps
            // negative differences after subtracting the two raw values.
            const auto previousTime = previous->timestamp.isValid() ? previous->timestamp.toMSecsSinceEpoch() : 0;
            const auto currentTime = point.timestamp.isValid() ? point.timestamp.toMSecsSinceEpoch() : 0;
            const auto elapsed = currentTime - previousTime;
            if (!m_hasMeasuredSpeed && speed == 0 && elapsed > 0) {
                double geodesicDistance = 0;
                GeographicLib::Geodesic::WGS84().Inverse(previous->position.latitude,
                    previous->position.longitude, point.position.latitude, point.position.longitude, geodesicDistance);
                if (std::isfinite(geodesicDistance))
                    speed = static_cast<float>(static_cast<float>(geodesicDistance) * 1000.0 / elapsed);
            }
        }
        return {distance, speed, point.elevation, static_cast<float>(point.horizontalDilutionOfPrecision)};
    }

private:
    bool m_hasMeasuredSpeed = false;
};

void extend(std::optional<Range> &range, double value)
{
    if (!std::isfinite(value))
        return;
    if (!range) {
        range = Range{value, value};
        return;
    }
    range->minimum = std::min(range->minimum, value);
    range->maximum = std::max(range->maximum, value);
}

bool accepts(const std::optional<Range> &range, double value)
{
    return !range || (value >= range->minimum && value <= range->maximum);
}

void copyExtensions(const OsmAnd::GpxExtensions &source, OsmAnd::GpxExtensions &destination)
{
    destination.value = source.value;
    destination.attributes = source.attributes;
    destination.extensions = source.extensions;
}
}

TrackFilter::Limits TrackFilter::limits(const Gpx &source)
{
    Limits result;
    qsizetype nonemptySegments = 0;
    qsizetype pointCount = 0;
    for (const auto &track : source.tracks) {
        for (const auto &segment : track->segments) {
            if (!segment->points.isEmpty()) {
                ++nonemptySegments;
                pointCount += segment->points.size();
            }
        }
    }
    // Android's GPX analysis excludes a lone single-point segment. Multiple
    // nonempty segments instead form a general segment that includes singletons.
    if (nonemptySegments == 1 && pointCount == 1)
        return result;
    Analysis analysis;
    bool elevationSpecified = false;
    const Gpx::WptPt *previous = nullptr;
    for (const auto &track : source.tracks) {
        for (const auto &segment : track->segments) {
            for (const auto &point : segment->points) {
                const auto sample = analysis.sample(*point, previous);
                previous = point.operator->();
                if (sample.speed > 0)
                    extend(result.speed, sample.speed);
                extend(result.altitude, sample.altitude);
                elevationSpecified |= sample.altitude > -100;
                if (sample.hdop > 0)
                    extend(result.hdop, sample.hdop);
            }
        }
    }
    if (result.speed)
        result.speed = Range{0, std::ceil(result.speed->maximum)};
    if (!elevationSpecified)
        result.altitude.reset();
    if (result.altitude) {
        // Android initializes its analysis minimum to 99999 before sampling.
        result.altitude->minimum = std::min(result.altitude->minimum, 99999.0);
        result.altitude = Range{std::floor(result.altitude->minimum), std::ceil(result.altitude->maximum)};
    }
    if (result.hdop)
        result.hdop = Range{std::floor(result.hdop->minimum), std::ceil(result.hdop->maximum)};
    return result;
}

TrackFilter::Result TrackFilter::apply(const Gpx &source, const Options &options)
{
    // Android disables a criterion when its analysis has no corresponding data.
    const auto available = limits(source);
    Result result;
    auto &output = result.document;
    output = std::make_shared<Gpx>();
    output->version = source.version;
    output->creator = source.creator;
    output->metadata = source.metadata;
    output->points = source.points;
    output->routes = source.routes;
    output->pointsGroups = source.pointsGroups;
    output->networkRouteKeyTags = source.networkRouteKeyTags;
    copyExtensions(source, *output);

    Analysis analysis;
    QList<double> analyzedSpeeds;
    QList<float> analyzedElevations;
    const Gpx::WptPt *previousAnalysisPoint = nullptr;
    for (const auto &track : source.tracks) {
        for (const auto &segment : track->segments) {
            for (const auto &point : segment->points) {
                analyzedSpeeds.append(analysis.sample(*point, previousAnalysisPoint).speed);
                analyzedElevations.append(static_cast<float>(point->elevation));
                previousAnalysisPoint = point.operator->();
            }
        }
    }
    qsizetype analyzedIndex = 0;
    for (const auto &track : source.tracks) {
        auto filteredTrack = std::make_shared<Gpx::Track>();
        filteredTrack->name = track->name;
        filteredTrack->description = track->description;
        copyExtensions(*track, *filteredTrack);
        for (const auto &segment : track->segments) {
            auto filteredSegment = std::make_shared<Gpx::TrkSegment>();
            filteredSegment->name = segment->name;
            double distance = 0;
            const Gpx::WptPt *previous = nullptr;
            const auto count = segment->points.size();
            result.inputPoints += count;
            for (qsizetype i = 0; i < count; ++i) {
                const auto &point = segment->points.at(i);
                double segmentDistance = 0;
                if (previous) {
                    segmentDistance = OsmAnd::Utilities::distance(previous->position, point->position);
                    if (!std::isfinite(segmentDistance))
                        segmentDistance = 0;
                }
                previous = point.operator->();
                distance += segmentDistance;
                const bool endpoint = (i == 0 || i == count - 1);
                const double speed = count == 1 ? static_cast<float>(point->speed) : analyzedSpeeds.at(analyzedIndex);
                const double elevation = count == 1 ? static_cast<float>(point->elevation) : analyzedElevations.at(analyzedIndex++);
                if ((available.speed && !accepts(options.speed, speed))
                    || (available.altitude && !accepts(options.altitude, elevation))
                    || (available.hdop && options.maximumHdop
                        && !(static_cast<float>(point->horizontalDilutionOfPrecision) <= *options.maximumHdop))
                    || (!endpoint && options.smoothingMeters > 0 && distance <= options.smoothingMeters))
                    continue;

                filteredSegment->points.append(point);
                ++result.retainedPoints;
                distance = 0;
            }
            if (count > 0 && filteredSegment->points.size() == count) {
                filteredTrack->segments.append(segment);
            } else if (!filteredSegment->points.isEmpty()) {
                copyExtensions(*segment, *filteredSegment);
                // Route instructions contain indexes into the original segment.
                filteredTrack->segments.append(filteredSegment);
            }
        }
        if (!filteredTrack->segments.isEmpty())
            output->tracks.append(filteredTrack);
    }
    return result;
}

TrackFilter::Result TrackFilter::applyForSavedCopy(const Gpx &source, const Options &options)
{
    auto filtered = apply(source, options);
    if (filtered.retainedPoints == 0)
        return filtered;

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

    return filtered;
}

std::optional<TrackFilter::Options> TrackFilter::parseOptions(const QVariantMap &input)
{
    TrackFilter::Options options;
    bool valid = false;
    const auto smoothing = input.value(QStringLiteral("smoothing"), 0).toDouble(&valid);
    if (!valid || !std::isfinite(smoothing) || smoothing < 0 || smoothing > 100 || std::floor(smoothing) != smoothing)
        return {};
    options.smoothingMeters = int(smoothing);

    const auto getRange = [&input](const QString &key, std::optional<TrackFilter::Range> &range) {
        if (!input.contains(key))
            return true;
        const auto bounds = input.value(key).toList();
        if (bounds.size() != 2)
            return false;
        bool minimumOk = false;
        bool maximumOk = false;
        const double minimum = bounds.at(0).toDouble(&minimumOk);
        const double maximum = bounds.at(1).toDouble(&maximumOk);
        if (!minimumOk || !maximumOk || !std::isfinite(minimum) || !std::isfinite(maximum) || maximum < minimum)
            return false;
        range = TrackFilter::Range{minimum, maximum};
        return true;
    };
    if (!getRange(QStringLiteral("speed"), options.speed)
        || !getRange(QStringLiteral("altitude"), options.altitude)
        || (options.speed && options.speed->minimum < 0))
        return {};

    if (input.contains(QStringLiteral("hdop"))) {
        const double hdop = input.value(QStringLiteral("hdop")).toDouble(&valid);
        if (!valid || !std::isfinite(hdop) || hdop < 0)
            return {};
        options.maximumHdop = hdop;
    }
    return options;
}
