#pragma once

#include <QList>
#include <QPair>
#include <QString>

struct RouteInfoRange {
    int firstEdge;
    int endEdge;
    QList<QPair<QString, QString>> tags;
};

inline const RouteInfoRange *findRouteInfoRange(const QList<RouteInfoRange> &ranges,
                                                int firstEdge, int lastEdge)
{
    for (const auto &range : ranges) {
        if (range.firstEdge <= firstEdge && range.endEdge >= lastEdge)
            return &range;
    }
    if (ranges.isEmpty())
        return nullptr;
    // Extend the first and last classified road to the track endpoints,
    // but never fill an internal metadata gap.
    if (lastEdge <= ranges.first().firstEdge)
        return &ranges.first();
    if (firstEdge >= ranges.last().endEdge)
        return &ranges.last();
    return nullptr;
}
