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
};
