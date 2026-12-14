#include "routing/RouteProvider.h"

#include <QCoreApplication>
#include <QGeoCoordinate>

bool RouteProvider::shouldSplitIntermediateDirection(qsizetype directionPoint, qsizetype stopPoint,
                                                       double targetDistance)
{
    return directionPoint > stopPoint && targetDistance > 50;
}

std::optional<RouteProvider::IntermediateDirections> RouteProvider::associateIntermediateDirections(
    const Route &route, const QList<QPointF> &stops)
{
    if (stops.size() != route.stopIndices.size())
        return std::nullopt;
    qsizetype previous = 0;
    for (const auto index : route.stopIndices) {
        if (index < previous || index < 0 || index >= route.points.size())
            return std::nullopt;
        previous = index;
    }
    previous = 0;
    for (const auto &step : route.steps) {
        if (step.pointIndex < previous || step.pointIndex < 0 || step.pointIndex >= route.points.size())
            return std::nullopt;
        previous = step.pointIndex;
    }
    for (const auto &point : stops)
        if (!QGeoCoordinate(point.y(), point.x()).isValid())
            return std::nullopt;

    IntermediateDirections result{route.steps, {}};
    qsizetype direction = 0;
    for (qsizetype stop = 0; stop < stops.size(); ++stop) {
        const auto location = route.stopIndices.at(stop);
        while (direction < result.directions.size()
               && result.directions.at(direction).pointIndex < location)
            ++direction;
        if (direction == result.directions.size()) {
            if (result.directions.isEmpty())
                return std::nullopt;
            Step straight{route.points.at(location), QCoreApplication::translate("RouteProvider", "Continue"),
                          0, location, QStringLiteral("C")};
            result.directions.append(straight);
        } else if (result.directions.at(direction).pointIndex >= location) {
            const auto &next = result.directions.at(direction).location;
            const auto target = stops.at(stop);
            const bool reserveDirection = stop + 1 < stops.size()
                && route.stopIndices.at(stop + 1) <= result.directions.at(direction).pointIndex;
            if (reserveDirection || shouldSplitIntermediateDirection(result.directions.at(direction).pointIndex, location,
                    QGeoCoordinate(next.y(), next.x()).distanceTo(QGeoCoordinate(target.y(), target.x())))) {
                Step straight{route.points.at(location), QCoreApplication::translate("RouteProvider", "Continue"),
                              0, location, QStringLiteral("C")};
                result.directions.insert(direction, straight);
            }
        }
        result.stopDirections.append(direction++);
    }
    return result;
}
