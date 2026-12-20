#pragma once

#include <OsmAndCore/GpxDocument.h>
#include "MeasurementEditState.h"

struct MeasurementEditState::SourcePoint {
    std::shared_ptr<const OsmAnd::GpxDocument::WptPt> waypoint;
    std::shared_ptr<const OsmAnd::GpxDocument::TrkSegment> segment;
};

struct MeasurementEditState::SavedSegment {
    std::shared_ptr<const OsmAnd::GpxDocument::TrkSegment> segment;
    std::shared_ptr<const OsmAnd::GpxDocument::Route> controls;
};

struct MeasurementEditState::SourceDocument {
    OsmAnd::Ref<OsmAnd::GpxDocument::Metadata> metadata;
    std::shared_ptr<const OsmAnd::GpxDocument::Track> track;
    QList<OsmAnd::Ref<OsmAnd::GpxDocument::WptPt>> points;
    QMap<QString, OsmAnd::Ref<OsmAnd::GpxDocument::PointsGroup>> pointsGroups;
    QString value;
    QHash<QString, QString> attributes;
    QList<OsmAnd::Ref<OsmAnd::GpxExtensions::GpxExtension>> extensions;
};


// Converts a prepared edit to and from GPX. Routing readiness and cache
// resolution remain the caller's responsibility.
class MeasurementGpx
{
public:
    struct Loaded {
        MeasurementEditState::State state;
        std::shared_ptr<const MeasurementEditState::SourceDocument> source;
    };
    struct Resolved {
        QList<RouteProvider::Route> legs; // indexed by the starting edit point
        QList<RouteProvider::Route> matchedSegments;
        bool routed = false;
    };
    static bool load(const OsmAnd::GpxDocument &document, int segment, int route, Loaded &loaded);
    static std::shared_ptr<OsmAnd::GpxDocument> exportGpx(
        const MeasurementEditState::State &state,
        const std::shared_ptr<const MeasurementEditState::SourceDocument> &source,
        const Resolved &resolved);
};
