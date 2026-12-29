#pragma once

#include "routing/RouteProvider.h"
#include <QGeoCoordinate>
#include <memory>

namespace OsmAnd {
class IMapRenderer;
class MapMarkersCollection;
class ResolvedMapStyle;
class VectorLinesCollection;
}

// Owned by the map renderer; snapshots are supplied with the GUI thread blocked.
class RouteRenderer
{
public:
    quint64 revision() const { return m_revision; }
    void synchronizeEndpoints(const QGeoCoordinate &start, const QGeoCoordinate &destination);
    void synchronize(quint64 revision, const QList<QPointF> &route, const QList<RouteProvider::TransitLeg> &legs);
    void invalidate();
    void update(OsmAnd::IMapRenderer &renderer, int zoom, qreal scale,
                const std::shared_ptr<const OsmAnd::ResolvedMapStyle> &style, bool night);

private:
    void updateEndpoints(OsmAnd::IMapRenderer &renderer, qreal scale);
    QGeoCoordinate m_start;
    QGeoCoordinate m_destination;
    std::shared_ptr<OsmAnd::MapMarkersCollection> m_flags;
    bool m_flagsPending = false;
    int m_flagUploadFrames = 0;
    qreal m_scale = 0;
    QList<QPointF> m_route;
    QList<RouteProvider::TransitLeg> m_legs;
    std::shared_ptr<OsmAnd::VectorLinesCollection> m_lines;
    std::shared_ptr<OsmAnd::MapMarkersCollection> m_stops;
    quint64 m_revision = 0;
    int m_zoom = 0;
    bool m_pending = false;
};
