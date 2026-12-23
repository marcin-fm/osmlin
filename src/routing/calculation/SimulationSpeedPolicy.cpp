#include "SimulationSpeedPolicy.h"

#include <QGeoCoordinate>

#include <algorithm>

namespace SimulationSpeedPolicy {

QList<double> edgeSpeeds(const QList<QPointF> &points, const QList<double> &edgeTimes,
                         const QList<double> &speedLimits, double fallbackSpeed)
{
    QList<double> speeds;
    speeds.reserve(std::max<qsizetype>(0, points.size() - 1));
    for (qsizetype edge = 0; edge + 1 < points.size(); ++edge) {
        double speed = fallbackSpeed;
        const double time = edgeTimes.value(edge);
        if (time > 0) {
            const QGeoCoordinate first(points.at(edge).y(), points.at(edge).x());
            const QGeoCoordinate second(points.at(edge + 1).y(), points.at(edge + 1).x());
            speed = first.distanceTo(second) / time;
        }
        const double limit = speedLimits.value(edge);
        if (limit > 0 && limit < 40.0)
            speed = std::min(speed, limit);
        speeds.append(speed);
    }
    return speeds;
}

}
