#include <OsmAndCore/QtExtensions.h>
#include "RouteInfoSegments.h"

#include <limits>

QList<int> RouteInfoSegments::routePointIndexes(const QList<OsmAnd::Ref<OsmAnd::GpxDocument::WptPt>> &points)
{
    QList<int> indexes;
    for (const auto &point : points) {
        bool ok = false;
        const int index = point ? point->getValues().value(QStringLiteral("trkpt_idx")).toInt(&ok) : -1;
        indexes.append(ok ? index : -1);
    }
    return indexes;
}

bool RouteInfoSegments::appendCovered(QList<Range> &destination, const std::optional<QList<Range>> &ranges,
                                      qsizetype pointCount, qsizetype offset)
{
    if (!ranges || ranges->isEmpty() || ranges->first().firstEdge != 0
        || ranges->last().endEdge != pointCount - 1)
        return false;
    for (auto range : *ranges) {
        range.firstEdge += offset;
        range.endEdge += offset;
        destination.append(range);
    }
    return true;
}

std::optional<QList<RouteInfoSegments::Range>> RouteInfoSegments::decode(
    const OsmAnd::GpxDocument::TrkSegment &segment, const QList<int> &routePointIndexes)
{
    if (segment.routeSegments.isEmpty() || segment.routeTypes.isEmpty() || segment.points.size() < 2)
        return std::nullopt;
    QList<Range> ranges;
    int previousEnd = 0;
    qint64 expectedStart = 0;
    bool validRoutePoints = true;
    for (qsizetype i = 0; i < routePointIndexes.size(); ++i)
        if (routePointIndexes[i] < 0 || routePointIndexes[i] >= segment.points.size()
            || (i && routePointIndexes[i] <= routePointIndexes[i - 1]))
            validRoutePoints = false;
    const bool usableRoutePoints = validRoutePoints && routePointIndexes.size() >= 2 && routePointIndexes.first() == 0
        && routePointIndexes.last() == segment.points.size() - 1;
    for (const auto &road : segment.routeSegments) {
        if (!road)
            return std::nullopt;
        bool startOk = false, lengthOk = false;
        auto start = road->startTrackPointIndex.toLongLong(&startOk);
        if (road->startTrackPointIndex.isEmpty() && usableRoutePoints) {
            start = expectedStart;
            startOk = true;
        }
        const auto signedLength = road->length.toLongLong(&lengthOk);
        if (!lengthOk || signedLength == std::numeric_limits<qint64>::min())
            return std::nullopt;
        const auto length = signedLength < 0 ? -signedLength : signedLength;
        if (!startOk || !lengthOk || start < previousEnd || length < 2
            || start >= segment.points.size() || length > segment.points.size() - start)
            return std::nullopt;
        Range range{int(start), int(start + length - 1), {}};
        const auto types = road->types.split(QLatin1Char(','), Qt::KeepEmptyParts);
        if (types.isEmpty())
            return std::nullopt;
        for (const auto &type : types) {
            bool ok = false;
            const int index = type.toInt(&ok);
            if (!ok || index < 0 || index >= segment.routeTypes.size() || !segment.routeTypes.at(index)
                || segment.routeTypes.at(index)->tag.isEmpty())
                return std::nullopt;
            const auto &entry = segment.routeTypes.at(index);
            range.tags.append({entry->tag, entry->value});
        }
        previousEnd = range.endEdge;
        const auto nextRoutePoint = routePointIndexes.indexOf(int(start + length));
        expectedStart = start + length - ((nextRoutePoint > 0 && nextRoutePoint < routePointIndexes.size() - 1) ? 0 : 1);
        ranges.append(range);
    }
    return ranges;
}
