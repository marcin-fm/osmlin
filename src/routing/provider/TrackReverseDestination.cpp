#include <OsmAndCore/GpxDocument.h>
#include <OsmAndCore/Utilities.h>

#include "TrackReverseDestination.h"

#include <QGeoCoordinate>

namespace TrackReverseDestination {
std::optional<QPointF> replacement(const RouteProvider::TrackSelection &selection,
                                   const QPointF &destination)
{
    // Android prepares ordinary track endpoints from non-empty segments, before
    // joining or trimming the calculated route. Do not guess for special GPX
    // formats, route-point selections, or selections whose raw indexes differ.
    const auto &document = *selection.document;
    if (selection.route >= 0 || document.creator == QStringLiteral("OsmAndRouterV2")
        || document.creator == QStringLiteral("OsmAndRouter")
        || document.creator.compare(QLatin1String("cloudmade"), Qt::CaseInsensitive) == 0)
        return {};
    QList<OsmAnd::Ref<OsmAnd::GpxDocument::TrkSegment>> segments;
    bool emptyBeforeSelection = false;
    int rawIndex = 0;
    for (const auto &track : document.tracks) {
        if (!track)
            return {};
        for (const auto &segment : track->segments) {
            if (!segment)
                return {};
            if (!segment->points.isEmpty() && !segment->routeSegments.isEmpty()
                && !segment->routeTypes.isEmpty())
                return {}; // Android's hasRoute() checks the whole file.
            if (segment->points.isEmpty() && rawIndex < selection.segment)
                emptyBeforeSelection = true;
            if ((selection.segment < 0 || rawIndex == selection.segment) && !segment->points.isEmpty())
                segments.append(segment);
            ++rawIndex;
        }
    }
    if (segments.isEmpty() || emptyBeforeSelection)
        return {};
    const auto &first = segments.first()->points.first();
    const auto &last = segments.last()->points.last();
    if (!first || !last
        || !QGeoCoordinate(first->position.latitude, first->position.longitude).isValid()
        || !QGeoCoordinate(last->position.latitude, last->position.longitude).isValid())
        return {};
    const QPointF firstPoint(first->position.longitude, first->position.latitude);
    const QPointF lastPoint(last->position.longitude, last->position.latitude);
    const auto &oldEnd = selection.reverse ? firstPoint : lastPoint;
    const auto &newEnd = selection.reverse ? lastPoint : firstPoint;
    if (OsmAnd::Utilities::distance(destination.x(), destination.y(), oldEnd.x(), oldEnd.y()) < 10.0)
        return newEnd;
    return {};
}
}
