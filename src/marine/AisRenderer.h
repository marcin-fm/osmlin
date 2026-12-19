#pragma once

#include "marine/AisReceiver.h"
#include <OsmAndCore/PointsAndAreas.h>
#include <QSize>
#include <memory>
#include <optional>

namespace OsmAnd { class IMapRenderer; class MapMarkersCollection; }

// Owned by the map renderer; synchronize is called with the GUI thread blocked.
class AisRenderer
{
public:
    static constexpr int MinimumZoom = 6;

    void synchronize(quint64 revision, const AisReceiver *receiver);
    void update(OsmAnd::IMapRenderer &renderer, int zoom, qreal scale,
                const QPointF &center, const QSize &size);
    std::optional<AisReceiver::MapTarget> targetAt(OsmAnd::IMapRenderer &renderer,
                                                   const OsmAnd::PointI &point, qreal scale) const;
    quint64 revision() const { return m_revision; }

private:
    QList<AisReceiver::MapTarget> m_targets, m_rendered;
    std::shared_ptr<OsmAnd::MapMarkersCollection> m_pins;
    quint64 m_revision = 0;
    bool m_pending = false;
    QPointF m_center;
    float m_zoom = -1, m_azimuth = 0;
};
