#include "TrackIntervals.h"
#include "TrackIntervalsLimits.h"

#include <cmath>


QVariantMap TrackIntervals::intervals(const QList<QList<Sample>> &sections, double interval, bool byDistance)
{
    QVariantList rows;
    bool truncated = false;
    for (const auto &section : sections) {
        if (section.size() < 2)
            continue;
        const auto &first = section.first();
        QPointF start = first.location;
        double distance = 0;
        double elapsed = 0;
        double startDistance = 0;
        double startTime = 0;
        double boundary = interval;
        const auto append = [&](const QPointF &end, double endDistance, double endTime) {
            if (rows.size() == intervalRowLimit) {
                truncated = true;
                return;
            }
            rows.append(QVariantMap{
                {QStringLiteral("start"), start},
                {QStringLiteral("end"), end},
                {QStringLiteral("distance"), endDistance - startDistance},
                {QStringLiteral("time"), endTime - startTime}});
            start = end;
            startDistance = endDistance;
            startTime = endTime;
        };

        for (qsizetype i = 1; i < section.size() && !truncated; ++i) {
            const auto &a = section.at(i - 1);
            const auto &b = section.at(i);
            const double edgeDistance = b.distance - a.distance;
            const double metric = byDistance ? distance : elapsed;
            const double edgeMetric = byDistance ? edgeDistance : b.edgeSeconds;
            // SplitMetric carries fractions forward, including multiple boundaries on a single edge.
            while (metric + edgeMetric > boundary && !truncated) {
                const double fraction = (boundary - metric) / edgeMetric;
                const double longitude = std::remainder(b.location.x() - a.location.x(), 360);
                const QPointF location(std::remainder(a.location.x() + fraction * longitude, 360),
                                       a.location.y() + fraction * (b.location.y() - a.location.y()));
                append(location, distance + fraction * edgeDistance, elapsed + fraction * b.edgeSeconds);
                boundary += interval;
            }
            distance += edgeDistance;
            elapsed += b.edgeSeconds;
        }
        if (!truncated)
            append(section.last().location, distance, elapsed);
        if (truncated)
            break;
    }
    return {{QStringLiteral("rows"), rows}, {QStringLiteral("truncated"), truncated}};
}
