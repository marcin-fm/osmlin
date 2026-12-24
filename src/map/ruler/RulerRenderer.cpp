#include <OsmAndCore/QtExtensions.h>

#include "RulerRenderer.h"

#include <OsmAndCore/Map/IMapRenderer.h>
#include <OsmAndCore/Utilities.h>
#include <algorithm>

namespace MapViewPrivate {

void RulerRenderer::synchronize(unsigned revision)
{
    if (m_revision == revision)
        return;
    m_revision = revision;
    m_points.reset();
    m_reported = {};
}

void RulerRenderer::resolve(OsmAnd::IMapRenderer &renderer, const OsmAnd::PointI &firstPixel,
                            const OsmAnd::PointI &secondPixel, bool twoFingers)
{
    OsmAnd::PointI first, second;
    m_twoFingers = twoFingers;
    if (renderer.getLocationFromScreenPoint(firstPixel, first)
        && (!m_twoFingers || renderer.getLocationFromScreenPoint(secondPixel, second)))
        m_points = m_twoFingers ? std::pair{first, second} : std::pair{first, first};
}

std::optional<RulerDisplay> RulerRenderer::update(OsmAnd::IMapRenderer &renderer,
                                                  const QGeoCoordinate &location, double scale, bool night)
{
    RulerDisplay display;
    if (m_points && (m_twoFingers || location.isValid())) {
        auto [start, end] = *m_points;
        if (!m_twoFingers) {
            start = OsmAnd::Utilities::convertLatLonTo31(
                {std::clamp(location.latitude(), -85.05112878, 85.05112878), location.longitude()});
        }
        OsmAnd::PointI startPixel, endPixel;
        if (renderer.obtainElevatedPointFromPosition(start, startPixel)
            && renderer.obtainElevatedPointFromPosition(end, endPixel)) {
            const auto a = OsmAnd::Utilities::convert31ToLatLon(start);
            const auto b = OsmAnd::Utilities::convert31ToLatLon(end);
            display = {{startPixel.x / scale, startPixel.y / scale},
                       {endPixel.x / scale, endPixel.y / scale},
                       QGeoCoordinate(a.latitude, a.longitude).distanceTo(
                           QGeoCoordinate(b.latitude, b.longitude)), night};
        }
    }
    if (display == m_reported)
        return std::nullopt;
    m_reported = display;
    return display;
}

}
