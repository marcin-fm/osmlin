#pragma once

#include <OsmAndCore/GpxDocument.h>
#include "RouteInfoRange.h"
#include <optional>

class RouteInfoSegments
{
public:
    using Range = RouteInfoRange;

    // Ranges use the unfiltered GPX track-point indexes, with endEdge exclusive.
    // Reject malformed or overlapping metadata rather than miscoloring a road.
    static std::optional<QList<Range>> decode(const OsmAnd::GpxDocument::TrkSegment &segment,
                                               const QList<int> &routePointIndexes = {});
    static QList<int> routePointIndexes(const QList<OsmAnd::Ref<OsmAnd::GpxDocument::WptPt>> &points);
    // Checks endpoints only: decoded ranges can legitimately have internal gaps.
    static bool appendCovered(QList<Range> &destination, const std::optional<QList<Range>> &ranges,
                              qsizetype pointCount, qsizetype offset);
};
