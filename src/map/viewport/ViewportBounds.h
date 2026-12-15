#pragma once

#include <QGeoRectangle>
#include <QPointF>
#include <QSize>
#include <QtMath>

#include <algorithm>
#include <cmath>

namespace ViewportBounds {

// project returns longitude and latitude in x and y, respectively.
template<typename Project>
QGeoRectangle calculate(const QPointF &center, float zoom, int minimumZoom, const QSize &size, Project project)
{
    if (qRound(zoom) < minimumZoom)
        return {};

    double west = 0, east = 0, south = center.y(), north = center.y();
    for (const auto &corner : {QPoint(0, 0), QPoint(size.width() - 1, 0),
             QPoint(0, size.height() - 1), QPoint(size.width() - 1, size.height() - 1)}) {
        QPointF point;
        if (!project(corner, point))
            return {};
        const auto offset = std::remainder(point.x() - center.x(), 360);
        west = std::min(west, offset);
        east = std::max(east, offset);
        south = std::min(south, point.y());
        north = std::max(north, point.y());
    }
    return QGeoRectangle({north, std::remainder(center.x() + west, 360)},
                         {south, std::remainder(center.x() + east, 360)});
}

} // namespace ViewportBounds
