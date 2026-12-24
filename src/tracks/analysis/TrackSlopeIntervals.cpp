#include "TrackIntervals.h"
#include "TrackIntervalsLimits.h"
#include "ElevationAnalysis.h"
#include "tracks/Tracks.h"

#include <cmath>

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
