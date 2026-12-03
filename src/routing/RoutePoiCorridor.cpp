#include "RoutePoiCorridor.h"

#include <QGeoCoordinate>
#include <QtMath>

#include <algorithm>
#include <cmath>

namespace {
constexpr int corridorZoom = 16;
constexpr int world = 1 << corridorZoom;
constexpr double mercatorLatitude = 85.0511287798066;
constexpr double earthCircumference = 40'030'000.0;

double tileLongitude(double longitude)
{
    return (longitude + 180.0) * world / 360.0;
}

double tileLatitude(double latitude)
{
    const auto angle = qDegreesToRadians(std::clamp(latitude, -mercatorLatitude, mercatorLatitude));
    return (1.0 - std::asinh(std::tan(angle)) / qDegreesToRadians(180.0)) * world / 2.0;
}
}

RoutePoiCorridor::RoutePoiCorridor(const QList<QPointF> &route, int radius)
{
    if (radius < 0)
        return;

    const auto add = [this](int left, int top, int right, int bottom) {
        const QRect rect(QPoint(left, top), QPoint(right, bottom));
        if (m_rectangles.isEmpty() || m_rectangles.constLast() != rect)
            m_rectangles.append(rect);
    };
    for (qsizetype i = 1; i < route.size(); ++i) {
        const auto start = route.at(i - 1);
        const auto end = route.at(i);
        if (!QGeoCoordinate(start.y(), start.x()).isValid() || !QGeoCoordinate(end.y(), end.x()).isValid())
            continue;

        const auto longitude = std::remainder(end.x() - start.x(), 360.0) + start.x();
        const auto [west, east] = std::minmax({start.x(), longitude});
        const auto [south, north] = std::minmax({start.y(), end.y()});
        // Use the smallest ground distance per tile in the padded latitude range.
        const auto latitude = std::min(mercatorLatitude, std::max(std::abs(south), std::abs(north))
                                                          + radius / 110'000.0);
        const auto padding = std::min(double(world), radius * world
                                      / (earthCircumference * std::cos(qDegreesToRadians(latitude))));
        int left = int(std::floor(tileLongitude(west) - padding));
        int right = int(std::floor(tileLongitude(east) + padding));
        const int top = std::clamp(int(std::floor(tileLatitude(north) - padding)), 0, world - 1);
        const int bottom = std::clamp(int(std::floor(tileLatitude(south) + padding)), 0, world - 1);
        if (right - left + 1 >= world) {
            add(0, top, world - 1, bottom);
            continue;
        }
        while (left < 0) {
            left += world;
            right += world;
        }
        while (left >= world) {
            left -= world;
            right -= world;
        }
        add(left, top, std::min(right, world - 1), bottom);
        if (right >= world)
            add(0, top, right - world, bottom);
    }
}

bool RoutePoiCorridor::containsTile(int x, int y, int zoom) const
{
    if (x < 0 || y < 0 || zoom < 0 || zoom > 31 || x >= (qint64(1) << zoom) || y >= (qint64(1) << zoom))
        return false;
    QRect coverage;
    if (zoom < corridorZoom) {
        const auto scale = 1 << (corridorZoom - zoom);
        coverage = QRect(x * scale, y * scale, scale, scale);
    } else {
        const auto shift = zoom - corridorZoom;
        coverage = QRect(x >> shift, y >> shift, 1, 1);
    }
    return std::any_of(m_rectangles.cbegin(), m_rectangles.cend(),
                       [&coverage](const auto &rect) { return rect.intersects(coverage); });
}
