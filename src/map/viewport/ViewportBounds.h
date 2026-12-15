#pragma once

#include <QGeoRectangle>
#include <QPointF>
#include <QSize>
#include <QtMath>

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace ViewportBounds {

inline double mapOpenZoom(int left, int top, int right, int bottom, const QSize &physicalSize,
                          int physicalTileSize, int minimumZoom, int detailZoom, int maximumZoom)
{
    const auto width = std::max<int64_t>(1, right - int64_t(left));
    const auto height = std::max<int64_t>(1, bottom - int64_t(top));
    const double fit = 0.80 * std::min(physicalSize.width() / double(width), physicalSize.height() / double(height));
    const double maxZoom = std::clamp(maximumZoom, 2, 16);
    const double fitZoom = std::log2(std::ldexp(fit / physicalTileSize, 31));
    // Compact regions benefit from street-level detail even if it crops their edges.
    const int minZoom = fitZoom >= 13 ? detailZoom : minimumZoom;
    return std::clamp(fitZoom, std::clamp(double(minZoom), 2.0, maxZoom), maxZoom);
}

inline double rotationSafeZoom(double longitudeWidth, int north, int south,
                               const QSizeF &logicalSize, int logicalTileSize)
{
    const double spanX = std::max(1.0, std::ldexp(longitudeWidth / 360.0, 31));
    const double spanY = std::max(1.0, double(south) - north);
    // Fit a circle so compass rotation does not crop either end.
    const double span = std::hypot(spanX, spanY);
    const double fit = 0.80 * std::min(logicalSize.width(), logicalSize.height()) / span;
    const double zoom = std::log2(std::ldexp(fit / logicalTileSize, 31));
    return std::clamp(zoom, 2.0, 17.0);
}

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
