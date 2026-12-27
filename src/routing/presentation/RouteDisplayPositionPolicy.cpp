#include "RouteDisplayPositionPolicy.h"

#include "../RouteProjection.h"

namespace RouteDisplayPositionPolicy {

QGeoPositionInfo displayPosition(const QGeoPositionInfo &fix, const RouteProvider::Route &route,
                                 const RouteProgress::Update *progress, bool snapToRoad,
                                 bool rerouting, bool fastProfile, bool *snapped)
{
    if (snapped)
        *snapped = false;
    if (!snapToRoad || !progress || progress->offRoute || rerouting)
        return fix;
    const auto result = snappedPosition(fix, route, progress->matchedEdge, fastProfile);
    if (!result)
        return fix;
    if (snapped)
        *snapped = true;
    return *result;
}

std::optional<QGeoPositionInfo> snappedPosition(const QGeoPositionInfo &fix,
                                                const RouteProvider::Route &route,
                                                qsizetype matchedEdge, bool fastProfile)
{
    if (matchedEdge < 0 || route.points.size() < 2 || matchedEdge >= route.points.size() - 1)
        return std::nullopt;

    const auto projected = RouteProjection::ontoSegment(fix.coordinate(),
        route.points.at(matchedEdge), route.points.at(matchedEdge + 1)).coordinate;
    const auto accuracy = fix.attribute(QGeoPositionInfo::HorizontalAccuracy);
    const double tolerance = accuracy > 0 ? 30 + accuracy : 60;
    if (!projected.isValid()
        || fix.coordinate().distanceTo(projected) >= (fastProfile ? tolerance : tolerance / 2))
        return std::nullopt;

    auto result = fix;
    result.setCoordinate(projected);
    return result;
}

}
