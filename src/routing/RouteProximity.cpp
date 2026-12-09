#include <OsmAndCore/QtExtensions.h>

#include "RouteProximity.h"

#include "RouteProjection.h"

#include <OsmAndCore/Utilities.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

QList<RouteProximity::Match> RouteProximity::find(const QList<QPointF> &route, const QList<Place> &places,
                                               double radius)
{
    if (route.size() < 2 || !std::isfinite(radius) || radius < 0)
        return {};

    // A degree of latitude is over 110 km everywhere. Skip edges that cannot be within the radius.
    const auto latitudeMargin = radius / 110'000;
    QList<Match> matches;
    for (const auto &place : places) {
        const QGeoCoordinate location(place.location.y(), place.location.x());
        if (!location.isValid())
            continue;

        Match nearest{place, -1, std::numeric_limits<double>::infinity(), false};
        for (qsizetype i = 1; i < route.size(); ++i) {
            const auto &start = route.at(i - 1);
            const auto &end = route.at(i);
            const auto [south, north] = std::minmax({start.y(), end.y()});
            if (location.latitude() < south - latitudeMargin || location.latitude() > north + latitudeMargin)
                continue;
            const auto projected = RouteProjection::ontoSegment(location, start, end);
            if (!projected.coordinate.isValid())
                continue;
            const auto deviation = OsmAnd::Utilities::distance(
                location.longitude(), location.latitude(),
                projected.coordinate.longitude(), projected.coordinate.latitude());
            if (deviation < nearest.deviation) {
                nearest.routeIndex = i;
                // Android's dist() compares each double distance to the
                // previously selected float, and stores the result as float.
                nearest.deviation = static_cast<float>(deviation);
                nearest.right = projected.right;
            }
        }
        if (nearest.deviation <= radius)
            matches.append(std::move(nearest));
    }

    // WaypointHelper.sortList compares the stored float deviation rather than
    // the original double precision distance.
    std::stable_sort(matches.begin(), matches.end(), [](const Match &first, const Match &second) {
        return first.routeIndex != second.routeIndex ? first.routeIndex < second.routeIndex
            : static_cast<float>(first.deviation) < static_cast<float>(second.deviation);
    });
    return matches;
}
