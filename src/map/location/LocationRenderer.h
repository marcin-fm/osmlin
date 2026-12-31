#pragma once

#include "map/LocationRadius.h"
#include <memory>

namespace OsmAnd { class IMapRenderer; class MapMarker; class MapMarkersCollection; }

// Owned by the render thread; synchronize runs while the GUI thread is blocked.
class LocationRenderer
{
public:
    void synchronize(const QGeoPositionInfo &fix, const QGeoPositionInfo &rawFix,
                     bool routing, bool snapped, bool fresh, int radiusOption,
                     int viewAngleOption, bool compassUp, double heading);
    void update(OsmAnd::IMapRenderer &renderer, qreal scale);
    const QGeoPositionInfo &fix() const { return m_fix; }

private:
    QGeoPositionInfo m_fix;
    LocationRadius::BearingState m_bearing;
    int m_radiusOption = LocationRadius::Both;
    bool m_snapped = false;
    bool m_moving = false;
    bool m_pending = false;
    double m_heading = 0;
    bool m_showHeading = false;
    std::shared_ptr<OsmAnd::MapMarkersCollection> m_markers;
    std::shared_ptr<OsmAnd::MapMarker> m_marker;
};
