#include "TrackStartPointFinder.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace {
constexpr double samePlace = 60;
constexpr double searchBack = 300;
constexpr double bearingDistance = 20;

QGeoCoordinate coordinate(const QPointF &point)
{
    return {point.y(), point.x()};
}

bool sameDirection(const QList<QPointF> &track, qsizetype index, double bearing)
{
    auto from = index;
    auto to = index;
    while (to < track.size() - 1 && coordinate(track.at(from)).distanceTo(coordinate(track.at(to))) < bearingDistance)
        ++to;
    while (from > 0 && coordinate(track.at(from)).distanceTo(coordinate(track.at(to))) < bearingDistance)
        --from;
    if (from == to)
        return true;
    const auto direction = coordinate(track.at(from)).azimuthTo(coordinate(track.at(to)));
    return std::abs(std::remainder(direction - bearing, 360.0)) <= 90;
}
}

qsizetype TrackStartPointFinder::find(const QList<QPointF> &track, const QGeoPositionInfo &position,
                                     double previousDistanceToFinish, bool routePoints)
{
    if (track.isEmpty() || !position.isValid())
        return 0;
    const bool recalculating = previousDistanceToFinish >= 0;
    QList<double> toFinish;
    qsizetype first = 0;
    if (recalculating) {
        toFinish.resize(track.size());
        first = track.size() - 1;
        while (first > 0) {
            const auto distance = toFinish.at(first) + coordinate(track.at(first - 1)).distanceTo(coordinate(track.at(first)));
            if (distance > previousDistanceToFinish + searchBack)
                break;
            toFinish[--first] = distance;
        }
    }

    QList<double> distances(track.size());
    const auto location = position.coordinate();
    double nearest = std::numeric_limits<double>::infinity();
    for (auto i = first; i < track.size(); ++i) {
        distances[i] = location.distanceTo(coordinate(track.at(i)));
        nearest = std::min(nearest, distances.at(i));
    }
    // At the start of a loop, keep the full loop even if its end is closer.
    if (first == 0 && distances.first() <= samePlace)
        return 0;

    const auto bearing = position.attribute(QGeoPositionInfo::Direction);
    const auto speed = position.attribute(QGeoPositionInfo::GroundSpeed);
    const bool moving = !routePoints && std::isfinite(bearing) && (!std::isfinite(speed) || speed >= 1);
    const auto nearDistance = nearest + samePlace;
    const auto leaveDistance = nearDistance + samePlace;
    qsizetype pick = first;
    int bestRank = -1;
    qsizetype passNearest = -1;
    for (auto i = first; i <= track.size(); ++i) {
        if (i < track.size() && distances.at(i) <= leaveDistance) {
            if (passNearest < 0 || distances.at(i) < distances.at(passNearest))
                passNearest = i;
            continue;
        }
        if (passNearest < 0)
            continue;
        if (distances.at(passNearest) <= nearDistance) {
            const bool advances = !recalculating || toFinish.at(i - 1) <= previousDistanceToFinish;
            const bool sameWay = !moving || sameDirection(track, passNearest, bearing);
            const int rank = (advances ? 2 : 0) + (sameWay ? 1 : 0);
            if (rank == 3)
                return passNearest;
            if (rank > bestRank) {
                bestRank = rank;
                pick = passNearest;
            }
        }
        passNearest = -1;
    }
    return pick;
}
