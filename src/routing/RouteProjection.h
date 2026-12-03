#pragma once

#include <QGeoCoordinate>
#include <QPointF>

#include <algorithm>
#include <cmath>

namespace RouteProjection {
struct Projection {
    QGeoCoordinate coordinate;
    bool right;
};

inline Projection ontoSegment(const QGeoCoordinate &fix, const QPointF &start, const QPointF &end)
{
    const QPointF direction(std::remainder(end.x() - start.x(), 360.0), end.y() - start.y());
    const QPointF offset(std::remainder(fix.longitude() - start.x(), 360.0), fix.latitude() - start.y());
    const double squaredLength = QPointF::dotProduct(direction, direction);
    if (squaredLength == 0)
        return {{start.y(), start.x()}, false};
    const double fraction = std::clamp(QPointF::dotProduct(offset, direction) / squaredLength, 0.0, 1.0);
    const auto point = start + fraction * direction;
    return {{point.y(), std::remainder(point.x(), 360.0)},
            direction.x() * offset.y() < direction.y() * offset.x()};
}
}
