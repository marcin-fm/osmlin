#pragma once

#include "StreetImageryTile.h"
#include <OsmAndCore/PointsAndAreas.h>
#include <memory>
#include <optional>

class StreetImageryLayer;
namespace OsmAnd { class IMapRenderer; class VectorLinesCollection; class MapMarkersCollection; }

// Owned and used by the map renderer; synchronize is called with the GUI thread blocked.
class StreetImageryRenderer
{
public:
    enum class Provider { Panoramax, Mapillary };
    explicit StreetImageryRenderer(Provider provider);

    void synchronize(quint64 revision, const StreetImageryLayer *layer);
    void update(OsmAnd::IMapRenderer &renderer, int zoom, qreal scale);
    std::optional<QString> pictureAt(OsmAnd::IMapRenderer &renderer, const OsmAnd::PointI &point, qreal scale) const;

private:
    const int m_sequenceZoom;
    const int m_pictureZoom;
    const quint32 m_color;
    StreetImagery::Tile m_features;
    std::shared_ptr<OsmAnd::VectorLinesCollection> m_lines;
    std::shared_ptr<OsmAnd::MapMarkersCollection> m_pins;
    quint64 m_revision = 0;
    int m_zoom = 0;
    bool m_pending = false;
};
