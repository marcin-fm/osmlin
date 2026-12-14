#include "TrackIntervals.h"
#include "../ElevationAnalysis.h"
#include "../Tracks.h"

#include <cmath>

namespace {
constexpr qsizetype intervalRowLimit = 5000;
}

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
QVariantMap TrackIntervals::slopeIntervals(const QList<QList<Sample>> &sections)
{
    enum Slope { Downhill, Flat, Uphill };
    static const QString labels[]{Tracks::tr("Downhill"), Tracks::tr("Flat"), Tracks::tr("Uphill")};
    QVariantList rows;
    bool truncated = false;
    for (const auto &section : sections) {
        const auto extrema = ElevationAnalysis::extrema(section);
        if (extrema.size() < 2)
            continue;
        const auto classify = [&section](qsizetype first, qsizetype last) {
            const double change = section.at(last).elevation - section.at(first).elevation;
            return std::abs(change) < 1 ? Flat : change > 0 ? Uphill : Downhill;
        };
        const auto append = [&](qsizetype first, qsizetype last, Slope slope, int number) {
            const auto &start = section.at(first);
            const auto &end = section.at(last);
            const double length = end.distance - start.distance;
            rows.append(QVariantMap{
                {QStringLiteral("title"), Tracks::tr("%1 %2").arg(labels[slope]).arg(number)},
                {QStringLiteral("start"), start.location},
                {QStringLiteral("end"), end.location},
                {QStringLiteral("distance"), length},
                {QStringLiteral("time"), end.elapsed - start.elapsed},
                {QStringLiteral("grade"), length > 0 ? 100 * (end.elevation - start.elevation) / length : 0}});
        };
        int counts[3]{};
        auto first = extrema.first();
        auto last = extrema.at(1);
        auto slope = classify(first, last);
        for (qsizetype i = 2; i < extrema.size(); ++i) {
            const auto next = extrema.at(i);
            const auto nextSlope = classify(last, next);
            if (slope != nextSlope) {
                if (rows.size() == intervalRowLimit)
                    break;
                append(first, last, slope, ++counts[slope]);
                first = last;
                slope = nextSlope;
            }
            last = next;
        }
        if (rows.size() == intervalRowLimit) {
            truncated = true;
            break;
        }
        append(first, last, slope, ++counts[slope]);
    }
    return {{QStringLiteral("rows"), rows}, {QStringLiteral("truncated"), truncated}};
}
