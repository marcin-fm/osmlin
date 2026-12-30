#pragma once

#include <OsmAndCore/GpxDocument.h>
#include <QDateTime>
#include <QUrl>
#include <QVariant>

class MeasureRoute;
namespace MeasurementRouteChecks {
using Document = std::shared_ptr<OsmAnd::GpxDocument>;
using Segment = std::shared_ptr<OsmAnd::GpxDocument::TrkSegment>;
using Segments = QList<OsmAnd::Ref<OsmAnd::GpxDocument::TrkSegment>>;
using Controls = std::shared_ptr<OsmAnd::GpxDocument::Route>;
void rollsBackAfterLaterLegFails(const Document &, const Segment &, const Controls &, const QUrl &);
void retainsMatchedTailWithoutMaps(MeasureRoute &, const QVariantList &, const Document &, const QVariant &);
void checksMatchedTimestamps(const Segments &);
void retainsGeometryAfterPlainSegmentEdit(const Document &, const Segments &);
void leavesMissingStartTimeUnset(const Document &, const Segment &, const QDateTime &, const QUrl &);
void roundTripsPlainAndRoutedSegments(const Document &, const Segment &);
}
