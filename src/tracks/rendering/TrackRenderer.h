#pragma once

#include "tracks/Tracks.h"
#include <OsmAndCore/PointsAndAreas.h>
#include <memory>
#include <optional>

class TrackRecorder;
class RouteLayers;
namespace OsmAnd {
class IMapRenderer;
class MapMarkersCollection;
class MapStylesCollection;
class ResolvedMapStyle;
class VectorLinesCollection;
}

// Owned by the map renderer; synchronize is called with the GUI thread blocked.
class TrackRenderer
{
public:
    static constexpr int WaypointMinimumZoom = 7;

    void synchronize(quint64 revision, quint64 waypointRevision, const Tracks *tracks,
                     const TrackRecorder *recorder);
    void invalidate() { m_pending = true; }
    void update(OsmAnd::IMapRenderer &renderer, int zoom, qreal scale,
                const std::shared_ptr<const OsmAnd::ResolvedMapStyle> &style,
                const std::shared_ptr<OsmAnd::MapStylesCollection> &styles, bool night,
                const QStringList &options, const QVariantMap &attributes, const RouteLayers &routeLayers);
    QList<Tracks::WaypointPin> waypointsAt(OsmAnd::IMapRenderer &renderer,
                                                  const OsmAnd::PointI &point, qreal scale) const;
    quint64 waypointRevision() const { return m_waypointRevision; }
    const QList<Tracks::WaypointPin> &visibleWaypoints() const { return m_waypoints; }

private:
    QList<Tracks::Segment> m_tracks;
    QList<Tracks::WaypointPin> m_waypoints;
    std::shared_ptr<OsmAnd::VectorLinesCollection> m_lines;
    std::shared_ptr<OsmAnd::MapMarkersCollection> m_endpoints;
    std::shared_ptr<OsmAnd::MapMarkersCollection> m_pins;
    quint64 m_revision = 0;
    quint64 m_waypointRevision = 0;
    int m_zoom = -1;
    bool m_pending = false;
    bool m_waypointsPending = false;
};
