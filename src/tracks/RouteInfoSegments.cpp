#include <OsmAndCore/QtExtensions.h>
#include "RouteInfoSegments.h"

#include <limits>

std::optional<QList<RouteInfoSegments::Range>> RouteInfoSegments::decode(
    const OsmAnd::GpxDocument::TrkSegment &segment)
{
    if (segment.routeSegments.isEmpty() || segment.routeTypes.isEmpty() || segment.points.size() < 2)
        return std::nullopt;
    QList<Range> ranges;
    int previousEnd = 0;
    for (const auto &road : segment.routeSegments) {
        if (!road)
            return std::nullopt;
        bool startOk = false, lengthOk = false;
        const auto start = road->startTrackPointIndex.toLongLong(&startOk);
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
        ranges.append(range);
    }
    return ranges;
}
