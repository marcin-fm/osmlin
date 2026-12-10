#include "TrackSlope.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace {
double distance(const QPointF &a, const QPointF &b)
{
    constexpr double rad = 3.14159265358979323846 / 180.0;
    const double lat = (b.y() - a.y()) * rad;
    const double lon = (b.x() - a.x()) * rad;
    const double slat = std::sin(lat / 2), slon = std::sin(lon / 2);
    const double h = slat * slat + std::cos(a.y() * rad) * std::cos(b.y() * rad) * slon * slon;
    return 2 * 6372800.0 * std::asin(std::sqrt(h));
}
}

std::optional<QList<double>> TrackSlope::calculate(const QList<QPointF> &points,
                                                    const QList<double> &elevations,
                                                    const std::atomic_bool &cancelled)
{
    if (cancelled.load(std::memory_order_relaxed) || points.size() != elevations.size())
        return std::nullopt;
    const auto stopped = [&] { return cancelled.load(std::memory_order_relaxed); };
    const auto n = points.size();
    if (!n)
        return QList<double>{};
    quint64 correctionBudget = quint64(n) * 64;
    auto values = elevations;
    QList<qsizetype> next(n, -1), previous(n, -1);
    qsizetype nearest = -1;
    for (qsizetype i = n; i-- > 0;) {
        if (stopped()) return std::nullopt;
        next[i] = nearest;
        if (!std::isnan(values[i])) nearest = i;
    }
    nearest = -1;
    for (qsizetype i = 0; i < n; ++i) {
        if (stopped()) return std::nullopt;
        previous[i] = nearest;
        if (std::isnan(values[i])) {
            double ld = 100, rd = 100;
            double le = std::numeric_limits<double>::quiet_NaN(), re = le;
            for (qsizetype j = nearest; j > 0; j = previous[j]) {
                if (stopped()) return std::nullopt;
                if (!correctionBudget--) return std::nullopt;
                const double d = distance(points[j], points[i]);
                if (d >= ld) break;
                ld = d; le = values[j];
            }
            for (qsizetype j = next[i]; j >= 0; j = next[j]) {
                if (stopped()) return std::nullopt;
                if (!correctionBudget--) return std::nullopt;
                const double d = distance(points[j], points[i]);
                if (d >= rd) break;
                rd = d; re = values[j];
            }
            if (!std::isnan(le) && !std::isnan(re)) values[i] = (le + re) / 2;
            else if (!std::isnan(re)) values[i] = re;
            else if (!std::isnan(le)) values[i] = le;
            else if (next[i] >= 0) values[i] = values[next[i]];
        }
        if (!std::isnan(values[i])) nearest = i;
    }
    for (qsizetype i = 2; i + 2 < n; ++i) {
        if (stopped()) return std::nullopt;
        values[i] = (values[i - 2] + values[i - 1] + values[i] + values[i + 1] + values[i + 2]) / 5;
    }
    QList<double> distances(n, 0), slopes(n, std::numeric_limits<double>::quiet_NaN());
    for (qsizetype i = 1; i < n; ++i) {
        if (stopped()) return std::nullopt;
        distances[i] = distances[i - 1] + distance(points[i - 1], points[i]);
    }
    for (qsizetype i = 0; i < n; ++i) {
        if (stopped()) return std::nullopt;
        const double low = distances[i] - 75, high = distances[i] + 75;
        if (low < 0 || high > distances.last()) continue;
        const auto loIt = std::upper_bound(distances.cbegin(), distances.cbegin() + i + 1, low);
        const auto hiIt = std::lower_bound(distances.cbegin() + i, distances.cend(), high);
        double lo = std::numeric_limits<double>::quiet_NaN(), hi = lo;
        if (loIt != distances.cbegin()) {
            const qsizetype j = loIt - distances.cbegin() - 1;
            if (distances[j] == low) lo = values[j];
            else {
                const double t = (low - distances[j]) / (distances[j + 1] - distances[j]);
                lo = (1 - t) * values[j] + t * values[j + 1];
            }
        }
        if (hiIt != distances.cend()) {
            const qsizetype j = hiIt - distances.cbegin();
            if (distances[j] == high) hi = values[j];
            else if (j > 0) {
                const double t = (high - distances[j - 1]) / (distances[j] - distances[j - 1]);
                hi = (1 - t) * values[j - 1] + t * values[j];
            }
        }
        slopes[i] = (hi - lo) / (high - low);
    }
    if (stopped()) return std::nullopt;
    return slopes;
}
