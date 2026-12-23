#include "RerouteDirectionPolicy.h"

#include "../RouteProjection.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace {
QGeoCoordinate coordinate(const QPointF &point)
{
    return {point.y(), point.x()};
}
}

bool RerouteDirectionPolicy::isAgainstMovement(const RouteProvider::Route &route,
                                                const QGeoPositionInfo &fix)
{
    const double bearing = fix.attribute(QGeoPositionInfo::Direction);
    if (!std::isfinite(bearing) || route.points.size() < 2)
        return false;

    const auto location = fix.coordinate();
    qsizetype bestEdge = 0;
    double bestDistance = std::numeric_limits<double>::infinity();
    const auto end = std::min<qsizetype>(15, route.points.size() - 1);
    for (qsizetype edge = 0; edge < end; ++edge) {
        const auto projection = RouteProjection::ontoSegment(location, route.points.at(edge),
                                                             route.points.at(edge + 1)).coordinate;
        const double distance = location.distanceTo(projection);
        if (distance < bestDistance) {
            bestEdge = edge;
            bestDistance = distance;
        }
    }

    const auto projection = RouteProjection::ontoSegment(location, route.points.at(bestEdge),
                                                         route.points.at(bestEdge + 1)).coordinate;
    auto from = projection;
    auto ahead = coordinate(route.points.at(bestEdge + 1));
    double remaining = 100;
    for (auto index = bestEdge + 1; index < route.points.size(); ++index) {
        ahead = coordinate(route.points.at(index));
        const double length = from.distanceTo(ahead);
        if (length >= remaining) {
            ahead = from.atDistanceAndAzimuth(remaining, from.azimuthTo(ahead));
            break;
        }
        remaining -= length;
        from = ahead;
    }

    const auto against = [&](const QGeoCoordinate &point) {
        return location.distanceTo(point) > 1
            && std::abs(std::remainder(bearing - location.azimuthTo(point), 360.0)) > 90;
    };
    return against(coordinate(route.points.at(bestEdge + 1))) && against(ahead);
}
