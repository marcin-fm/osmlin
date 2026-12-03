#include <OsmAndCore/QtExtensions.h>

#include "TransportStops.h"

#include <QGeoCoordinate>
#include <QSet>

#include <OsmAndCore/Data/TransportRoute.h>
#include <OsmAndCore/Data/TransportStop.h>
#include <OsmAndCore/IObfsCollection.h>
#include <OsmAndCore/ObfDataInterface.h>
#include <OsmAndCore/Search/TransportStopsInAreaSearch.h>
#include <OsmAndCore/Utilities.h>

#include <algorithm>
#include <limits>
#include <tuple>
#include <utility>

namespace {
QPointF point(const OsmAnd::LatLon &location)
{
    return {location.longitude, location.latitude};
}

TransportStops::Line makeLine(const OsmAnd::TransportRoute &route, const QString &stopName,
                              bool nearby, const QString &language)
{
    TransportStops::Line line;
    line.name = route.getName(language, false);
    line.stopName = stopName;
    line.nearby = nearby;
    line.geometry.line = route.ref;
    line.geometry.type = route.type;
    line.geometry.colorAttribute = route.color;
    for (const auto &stop : route.forwardStops) {
        if (stop->isMissingStop() || stop->isDeleted())
            continue;
        line.stopNames.append(stop->getName(language, false));
        line.geometry.stopLocations.append(point(stop->location));
    }
    for (const auto &way : route.forwardWays31) {
        QList<QPointF> path;
        for (const auto &position : way)
            path.append(point(OsmAnd::Utilities::convert31ToLatLon(position)));
        if (path.size() > 1)
            line.geometry.paths.append(std::move(path));
    }
    if (line.geometry.paths.isEmpty() && line.geometry.stopLocations.size() > 1) {
        line.geometry.paths.append(line.geometry.stopLocations);
        line.geometry.estimated = true;
    }
    return line;
}
}

TransportStops::Stop TransportStops::find(const std::shared_ptr<const OsmAnd::IObfsCollection> &collection,
                                          quint64 id, const QPointF &location, const QString &language)
{
    constexpr double nearbyRadius = 150;
    const QGeoCoordinate selected(location.y(), location.x());
    if (!collection || !selected.isValid())
        return {};

    constexpr auto shift = 31 - OsmAnd::TransportStopsInAreaSearch::TRANSPORT_STOP_ZOOM;
    const auto tile = [](qint64 value) {
        return int(std::clamp<qint64>(value, 0, std::numeric_limits<qint32>::max()) >> shift);
    };
    const auto area31 = OsmAnd::Utilities::boundingBox31FromAreaInMeters(
        nearbyRadius, OsmAnd::Utilities::convertLatLonTo31({location.y(), location.x()}));
    const OsmAnd::AreaI area(tile(area31.top()), tile(area31.left()), tile(area31.bottom()), tile(area31.right()));
    const auto data = collection->obtainDataInterface(
        &area, OsmAnd::MinZoomLevel, OsmAnd::MaxZoomLevel, OsmAnd::ObfDataTypesMask().set(OsmAnd::ObfDataType::Transport));

    struct Match {
        std::shared_ptr<const OsmAnd::TransportStop> stop;
        double distance;
    };
    QList<Match> matches;
    QList<std::shared_ptr<const OsmAnd::TransportStop>> stops;
    OsmAnd::ObfSectionInfo::StringTable names;
    data->searchTransportIndex(&stops, &area, &names);
    Stop result;
    bool found = false;
    for (const auto &stop : stops) {
        if (stop->isDeleted() || stop->isMissingStop())
            continue;
        const auto distance = selected.distanceTo(QGeoCoordinate(stop->location.latitude, stop->location.longitude));
        if (stop->id.id == id) {
            found = true;
            result.name = stop->getName(language, false);
        }
        if (distance <= nearbyRadius)
            matches.append({stop, distance});
    }
    if (!found)
        return {};

    const auto isLocal = [&](const Match &match) {
        return match.stop->id.id == id
            || (match.distance <= 20 && !result.name.isEmpty() && match.stop->getName(language, false) == result.name);
    };
    std::sort(matches.begin(), matches.end(), [&](const Match &left, const Match &right) {
        return std::pair(!isLocal(left), left.distance) < std::pair(!isLocal(right), right.distance);
    });
    QSet<QString> seen;
    for (const auto &match : std::as_const(matches)) {
        QList<std::shared_ptr<const OsmAnd::TransportRoute>> routes;
        data->getTransportRoutes(match.stop, &routes);
        std::sort(routes.begin(), routes.end(), [](const auto &left, const auto &right) {
            return std::tuple(left->type, left->ref, left->id.id) < std::tuple(right->type, right->ref, right->id.id);
        });
        for (const auto &route : std::as_const(routes)) {
            const auto key = route->type + QLatin1Char(':') + (route->ref.isEmpty() ? QString::number(route->id.id) : route->ref);
            if (seen.contains(key) || match.stop->isRouteDeleted(route->id.id))
                continue;
            seen.insert(key);
            result.lines.append(makeLine(*route, match.stop->getName(language, false), !isLocal(match), language));
        }
    }
    return result;
}
