#pragma once

#include <QGeoCoordinate>
#include <QPointF>

#include <algorithm>
#include <cmath>

namespace RouteProjection {
// Android's Location.distanceTo returns the WGS84 Vincenty distance as a float.
inline float androidDistance(const QGeoCoordinate &from, const QGeoCoordinate &to)
{
    constexpr double rad = 3.14159265358979323846 / 180.0;
    constexpr double a = 6378137.0, b = 6356752.3142;
    constexpr double f = (a - b) / a;
    const double u1 = std::atan((1 - f) * std::tan(from.latitude() * rad));
    const double u2 = std::atan((1 - f) * std::tan(to.latitude() * rad));
    const double cu1 = std::cos(u1), cu2 = std::cos(u2), su1 = std::sin(u1), su2 = std::sin(u2);
    const double l = to.longitude() * rad - from.longitude() * rad;
    double lambda = l, sigma = 0, deltaSigma = 0, A = 0;
    for (int i = 0; i < 20; ++i) {
        const double previous = lambda;
        const double sl = std::sin(lambda), cl = std::cos(lambda);
        const double x = cu2 * sl, y = cu1 * su2 - su1 * cu2 * cl;
        const double ss = std::sqrt(x * x + y * y), cs = su1 * su2 + cu1 * cu2 * cl;
        sigma = std::atan2(ss, cs);
        const double sa = ss == 0 ? 0 : cu1 * cu2 * sl / ss;
        const double csa = 1 - sa * sa;
        const double c2 = csa == 0 ? 0 : cs - 2 * su1 * su2 / csa;
        const double u = csa * (a * a - b * b) / (b * b);
        A = 1 + u / 16384 * (4096 + u * (-768 + u * (320 - 175 * u)));
        const double B = u / 1024 * (256 + u * (-128 + u * (74 - 47 * u)));
        const double C = f / 16 * csa * (4 + f * (4 - 3 * csa));
        deltaSigma = B * ss * (c2 + B / 4 * (cs * (-1 + 2 * c2 * c2)
            - B / 6 * c2 * (-3 + 4 * ss * ss) * (-3 + 4 * c2 * c2)));
        lambda = l + (1 - C) * f * sa * (sigma + C * ss * (c2 + C * cs * (-1 + 2 * c2 * c2)));
        if (std::abs((lambda - previous) / lambda) < 1e-12)
            break;
    }
    return static_cast<float>(b * A * (sigma - deltaSigma));
}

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
