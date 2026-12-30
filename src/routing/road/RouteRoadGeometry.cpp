#include <OsmAndCore/QtExtensions.h>

#include "routing/RouteProvider.h"
#include <OsmAndCore/Utilities.h>
#include <binaryRoutePlanner.h>
#include <algorithm>
#include <cmath>
#include <limits>

namespace {
QPointF coordinate(int x, int y)
{
    const auto location = OsmAnd::Utilities::convert31ToLatLon({x, y});
    return {location.longitude, location.latitude};
}

auto point31(const QPointF &point)
{
    return OsmAnd::Utilities::convertLatLonTo31({point.y(), point.x()});
}
}

void RouteProvider::Route::updateTerminalTunnelWarnings()
{
    for (auto &alarm : alarms) {
        if (alarm.type == AlarmType::Tunnel)
            alarm.terminalTunnel = !points.isEmpty() && alarm.last == points.size() - 1;
    }
}

double RouteProvider::Route::maximumSpeedAt(qsizetype edge) const
{
    const auto span = std::upper_bound(roads.cbegin(), roads.cend(), edge,
        [](qsizetype point, const RoadSpan &road) { return point < road.last; });
    return span != roads.cend() && span->first <= edge ? span->maximumSpeed : 0;
}

std::optional<RouteProvider::Road> RouteProvider::roadOnRoute(const Route &route, const QPointF &point, double radius)
{
    const auto tap = point31(point);
    std::optional<Road> selected;
    for (const auto &span : route.roads) {
        for (auto i = span.first; i < span.last; ++i) {
            const auto start = point31(route.points.at(i));
            const auto end = point31(route.points.at(i + 1));
            const auto [x, y] = getProjectionPoint(tap.x, tap.y, start.x, start.y, end.x, end.y);
            const auto distance = OsmAnd::Utilities::measuredDist31(tap.x, tap.y, x, y);
            if (distance <= radius) {
                selected = span.road;
                selected->location = coordinate(x, y);
                radius = distance;
            }
        }
    }
    return selected;
}

double RouteProvider::RoadSpeed::distanceTo(const QPointF &point) const
{
    const auto position = point31(point);
    auto distance = std::numeric_limits<double>::infinity();
    for (qsizetype i = 1; i < points.size(); ++i) {
        const auto start = point31(points.at(i - 1));
        const auto end = point31(points.at(i));
        const auto [x, y] = getProjectionPoint(position.x, position.y, start.x, start.y, end.x, end.y);
        distance = std::min(distance, OsmAnd::Utilities::measuredDist31(position.x, position.y, x, y));
    }
    return distance;
}

double RouteProvider::RoadSpeed::forBearing(double bearing) const
{
    // RouteDataObject.bearingVsRouteDirection() uses the start of the way.
    return !std::isfinite(bearing) || bearing < 0 || std::abs(std::remainder(bearing - forwardBearing, 360.0)) < 90
        ? forward : backward;
}
