#include <OsmAndCore/Utilities.h>

#include "RouteStopOrder.h"

#include <QVector>

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

namespace
{
double stopDistance(const QGeoCoordinate &from, const QGeoCoordinate &to)
{
    return std::nearbyint(OsmAnd::Utilities::distance(
        from.longitude(), from.latitude(), to.longitude(), to.latitude()));
}

QGeoCoordinate coordinate(const QPointF &point)
{
    return QGeoCoordinate(point.y(), point.x());
}

bool improveExactly(QList<QPointF> &stops, const QList<QGeoCoordinate> &path)
{
    const int count = stops.size();
    const int states = 1 << count;
    const double infinity = std::numeric_limits<double>::infinity();
    QVector<double> distances(path.size() * path.size());
    for (int i = 0; i < path.size(); ++i)
        for (int j = 0; j < path.size(); ++j)
            distances[i * path.size() + j] = stopDistance(path.at(i), path.at(j));
    const auto distance = [&distances, &path](int i, int j) {
        return distances[i * path.size() + j];
    };
    QVector<double> costs(states * count, infinity);
    QVector<int> previous(states * count, -1);
    for (int i = 0; i < count; ++i)
        costs[(1 << i) * count + i] = distance(0, i + 1);
    for (int mask = 1; mask < states; ++mask) {
        for (int last = 0; last < count; ++last) {
            if (!(mask & (1 << last)))
                continue;
            const int rest = mask ^ (1 << last);
            if (!rest)
                continue;
            for (int prior = 0; prior < count; ++prior) {
                if (!(rest & (1 << prior)))
                    continue;
                const double candidate = costs[rest * count + prior] + distance(prior + 1, last + 1);
                const int index = mask * count + last;
                if (candidate < costs[index]) {
                    costs[index] = candidate;
                    previous[index] = prior;
                }
            }
        }
    }
    double existing = 0;
    for (int i = 0; i + 1 < path.size(); ++i)
        existing += distance(i, i + 1);
    double best = existing;
    int last = -1;
    for (int i = 0; i < count; ++i) {
        const double candidate = costs[(states - 1) * count + i] + distance(i + 1, count + 1);
        if (candidate < best) {
            best = candidate;
            last = i;
        }
    }
    if (last == -1)
        return false;
    QList<QPointF> sorted(count);
    int mask = states - 1;
    for (int i = count - 1; i >= 0; --i) {
        sorted[i] = stops.at(last);
        const int prior = previous[mask * count + last];
        mask ^= 1 << last;
        last = prior;
    }
    stops = std::move(sorted);
    return true;
}

bool improveHeuristically(QList<QPointF> &stops, QList<QGeoCoordinate> path)
{
    constexpr int maxPasses = 8;
    constexpr qsizetype maxSpan = 64;
    bool changed = false;
    for (int pass = 0; pass < maxPasses; ++pass) {
        bool improved = false;
        for (qsizetype first = 1; first < path.size() - 2; ++first) {
            const auto &before = path.at(first - 1);
            for (qsizetype last = first + 1; last < std::min(first + maxSpan, path.size() - 1); ++last) {
                const auto &a = path.at(first);
                const auto &b = path.at(last);
                const auto &after = path.at(last + 1);
                const auto original = stopDistance(before, a) + stopDistance(b, after);
                const auto reversed = stopDistance(before, b) + stopDistance(a, after);
                if (reversed < original) {
                    std::reverse(path.begin() + first, path.begin() + last + 1);
                    improved = true;
                }
            }
        }
        if (!improved)
            break;
        changed = true;
    }
    if (!changed)
        return false;
    for (qsizetype i = 0; i < stops.size(); ++i)
        stops[i] = {path.at(i + 1).longitude(), path.at(i + 1).latitude()};
    return true;
}
}

bool RouteStopOrder::improve(QList<QPointF> &stops, const QGeoCoordinate &resolvedStart,
                             const QPointF &destination)
{
    if (stops.size() < 2)
        return false;
    QList<QGeoCoordinate> path;
    path.reserve(stops.size() + 2);
    path.append(resolvedStart);
    for (const auto &stop : stops)
        path.append(coordinate(stop));
    path.append(coordinate(destination));
    if (stops.size() <= 12)
        return improveExactly(stops, path);
    return improveHeuristically(stops, std::move(path));
}
