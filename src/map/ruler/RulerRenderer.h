#pragma once

#include "RulerDisplay.h"

#include <OsmAndCore/PointsAndAreas.h>
#include <QGeoCoordinate>
#include <optional>
#include <utility>

namespace OsmAnd { class IMapRenderer; }

namespace MapViewPrivate {

// Render-thread state only; the renderer retains graphics and GUI delivery ownership.
class RulerRenderer
{
public:
    void synchronize(unsigned revision);
    void resolve(OsmAnd::IMapRenderer &renderer, const OsmAnd::PointI &firstPixel,
                 const OsmAnd::PointI &secondPixel, bool twoFingers);
    std::optional<RulerDisplay> update(OsmAnd::IMapRenderer &renderer,
                                       const QGeoCoordinate &location, double scale, bool night);
    unsigned revision() const { return m_revision; }

private:
    std::optional<std::pair<OsmAnd::PointI, OsmAnd::PointI>> m_points;
    RulerDisplay m_reported;
    bool m_twoFingers = false;
    unsigned m_revision = 0;
};

}
