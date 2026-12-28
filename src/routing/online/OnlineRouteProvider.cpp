#include <OsmAndCore/QtExtensions.h>

#include "OnlineRouteProvider.h"
#include "OnlineRouteDecoder.h"
#include "OnlineRouteRequest.h"
#include "routing/provider/RouteProviderInternal.h"

#include <OsmAndCore/GpxDocument.h>

#include <QBuffer>
#include <QCoreApplication>
#include <QtMath>

#include <algorithm>
#include <limits>
#include <numeric>
#include <utility>

namespace {

using Gpx = OsmAnd::GpxDocument;

RouteProvider::Route prepareMatchedRoute(const RouteProvider::Route &matched,
                                         const RouteProvider::Route &original,
                                         const QString &profile, const QDateTime &startTime,
                                         const RouteProvider::Options &offline)
{
    const QList<QPointF> endpoints{matched.points.constFirst(), matched.points.constLast()};
    auto document = RouteProvider::exportMeasurement(endpoints, {profile, profile}, {matched});
    document->creator = QStringLiteral("OsmAndRouterV2");
    RouteProvider::TrackSelection selection;
    selection.document = document;
    RouteProvider::TrackApproach approach;
    approach.fromBeginning = true;
    approach.routeConnections = false;
    auto result = RouteProvider::followTrack(selection, {}, profile, approach, offline);
    if (!result.error.isEmpty() || result.points.size() < 2)
        return result;
    result.geometry = matched.geometry;
    auto segment = document->tracks.first()->segments.first();
    QList<qsizetype> exportedIndices;
    const auto exportedPoints = RouteProviderInternal::gpxPoints(segment->points, &exportedIndices, offline.progress);
    if (exportedPoints != result.points)
        return RouteProvider::Route{};
    for (const auto index : matched.approximationIndices) {
        if (index < 0 || index >= exportedIndices.size())
            return RouteProvider::Route{};
        result.approximationIndices.append(exportedIndices.at(index));
    }
    result.gpx = document;

    // Merge elapsed time for source anchors collapsed onto the same matched point.
    const auto &indices = result.approximationIndices;
    const bool validMapping = indices.size() == original.points.size()
        && original.edgeTimes.size() + 1 == original.points.size()
        && !indices.isEmpty() && indices.first() == 0 && indices.last() == result.points.size() - 1
        && std::is_sorted(indices.cbegin(), indices.cend());
    if (startTime.isValid() && validMapping) {
        double elapsed = 0;
        qsizetype previous = 0;
        for (qsizetype i = 1; i < indices.size(); ++i) {
            elapsed += original.edgeTimes.at(i - 1);
            if (indices.at(i) > previous) {
                RouteProviderInternal::addSegmentTime(
                    result, previous, indices.at(i), elapsed, RouteProvider::profileSpeed(profile));
                previous = indices.at(i);
                elapsed = 0;
            }
        }
        if (elapsed > 0 && !result.edgeTimes.isEmpty())
            result.edgeTimes.last() += elapsed;
        result.duration = std::accumulate(result.edgeTimes.cbegin(), result.edgeTimes.cend(), 0.0);
        if (exportedIndices.size() == segment->points.size()) {
            double seconds = 0;
            segment->points[0]->timestamp = startTime;
            for (qsizetype i = 1; i < segment->points.size(); ++i) {
                for (auto index = exportedIndices.at(i - 1); index < exportedIndices.at(i); ++index)
                    seconds += result.edgeTimes.at(index);
                segment->points[i]->timestamp = startTime.addMSecs(qRound64(seconds * 1000));
            }
            qsizetype bundleIndex = 0;
            for (auto &bundle : segment->routeSegments) {
                bool okStart = false, okLength = false;
                const auto first = bundle->startTrackPointIndex.toLongLong(&okStart);
                const auto length = bundle->length.toLongLong(&okLength);
                if (okStart && okLength && first >= 0 && length >= 2
                    && first + length <= segment->points.size()) {
                    double bundleTime = 0;
                    for (qsizetype i = exportedIndices.at(first); i < exportedIndices.at(first + length - 1); ++i)
                        bundleTime += result.edgeTimes.at(i);
                    bundle->segmentTime = QString::number(bundleTime, 'f', 3);
                    for (auto &extension : segment->extensions) {
                        if (extension->name == QLatin1String("route")
                            && bundleIndex < extension->subextensions.size())
                            extension->subextensions[bundleIndex]->attributes.insert(
                                QStringLiteral("segmentTime"), bundle->segmentTime);
                    }
                }
                ++bundleIndex;
            }
        }
    }
    return result;
}

RouteProvider::Route decodeGpx(const QByteArray &payload, const QList<QPointF> &stops,
                               const RouteProvider::Options &options, const QList<QUrl> &maps,
                               const QString &profile)
{
    using namespace RouteProvider;
    QBuffer buffer;
    buffer.setData(payload);
    buffer.open(QIODevice::ReadOnly);
    auto document = Gpx::loadFrom(buffer);
    if (!document) {
        Route route;
        route.error = QCoreApplication::translate("RouteProvider", "Invalid GPX routing response.");
        return route;
    }
    TrackSelection selection;
    selection.document = document;
    selection.connectRoutePointsStraight = true;
    TrackApproach approach;
    approach.fromBeginning = true;
    Options offline;
    offline.progress = options.progress;
    auto route = followTrack(selection, {}, profile, approach, offline);
    if (options.progress && options.progress->cancelled)
        return {};
    if (route.points.size() < 2) {
        route.error = QCoreApplication::translate("RouteProvider", "GPX routing response contains no route.");
        return route;
    }

    QDateTime externalStartTime;
    if (options.onlineGpxTimestamps) {
        QList<QDateTime> times;
        QList<QPointF> points;
        for (const auto &track : document->tracks)
            for (const auto &segment : track->segments)
                for (const auto &point : segment->points) {
                    if (options.progress && options.progress->cancelled)
                        return {};
                    points.append({point->position.longitude, point->position.latitude});
                    times.append(point->timestamp);
                }
        if (points == route.points && times.size() == route.points.size()) {
            QList<double> durations;
            for (qsizetype i = 1; i < times.size(); ++i) {
                if (!times.at(i - 1).isValid() || !times.at(i).isValid() || times.at(i) <= times.at(i - 1)) {
                    durations.clear();
                    break;
                }
                durations.append(times.at(i - 1).msecsTo(times.at(i)) / 1000.0);
            }
            if (durations.size() == route.points.size() - 1) {
                route.edgeTimes = durations;
                route.duration = std::accumulate(durations.cbegin(), durations.cend(), 0.0);
                externalStartTime = times.first();
            }
        }
    }
    if (options.onlineGpxApproximate) {
        const auto approximationProfile = options.onlineGpxApproximationProfile.isEmpty()
            ? profile : options.onlineGpxApproximationProfile;
        auto approximated = approximateTrack(maps, route.points, approximationProfile, 50.0, options, options.progress);
        if (options.progress && options.progress->cancelled)
            return {};
        if (approximated.error.isEmpty() && approximated.points.size() >= 2) {
            auto prepared = prepareMatchedRoute(approximated, route, approximationProfile, externalStartTime, offline);
            if (prepared.error.isEmpty() && prepared.points.size() >= 2)
                route = std::move(prepared);
        }
    }
    qsizetype from = 0;
    for (const auto &stop : stops) {
        double best = std::numeric_limits<double>::infinity();
        qsizetype nearest = from;
        for (qsizetype i = from; i < route.points.size(); ++i) {
            if (options.progress && options.progress->cancelled)
                return {};
            const auto delta = route.points.at(i) - stop;
            const auto distance = delta.x() * delta.x() + delta.y() * delta.y();
            if (distance < best) { best = distance; nearest = i; }
        }
        route.stopIndices.append(nearest);
        from = nearest;
    }
    return route;
}

} // namespace

RouteProvider::Route OnlineRouteProvider::calculate(const QPointF &start, const QPointF &end,
                                                     const QList<QPointF> &stops,
                                                     const RouteProvider::Options &options,
                                                     const QList<QUrl> &maps, const QString &profile)
{
    const auto response = OnlineRouteRequest::fetch(start, end, stops, options);
    if (!response.error.isEmpty()) {
        RouteProvider::Route route;
        route.error = response.error;
        return route;
    }
    if (options.onlineProvider == QLatin1String("gpx")) {
        return decodeGpx(response.payload, stops, options, maps, profile);
    }
    QList<QPointF> waypoints{start};
    waypoints.append(stops);
    waypoints.append(end);
    return OnlineRouteDecoder::decode(response.payload, options.onlineProvider, stops, waypoints);
}
