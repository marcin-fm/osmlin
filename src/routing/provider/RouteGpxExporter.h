#pragma once

#include "routing/RouteProvider.h"

#include <OsmAndCore/GpxDocument.h>
#include <routeSegmentResult.h>

#include <memory>
#include <vector>

namespace RouteGpxExporter {
std::shared_ptr<OsmAnd::GpxDocument::RouteSegment> savedSegment(const QHash<QString, QString> &attributes);
using NativeSegments = std::vector<std::shared_ptr<RouteSegmentResult>>;
std::shared_ptr<OsmAnd::GpxDocument::TrkSegment> exportSegment(
    const NativeSegments &segments, std::vector<int> routePoints = {});
std::shared_ptr<OsmAnd::GpxDocument> exportMeasurement(
    const QList<QPointF> &points, const QList<QString> &profiles,
    const QList<RouteProvider::Route> &legs, const QDateTime &approximationStart);
} // namespace RouteGpxExporter
