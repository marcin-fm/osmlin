#include <OsmAndCore/QtExtensions.h>

#include "AutoZoom.h"
#include <OsmAndCore/Map/IMapRenderer.h>
#include <OsmAndCore/Utilities.h>
#include <algorithm>
#include <cmath>

void AutoZoom::start(OsmAnd::IMapRenderer &renderer, const QSize &size, const QPointF &position, double distance)
{
    const OsmAnd::LatLon origin(std::clamp(position.y(), -85.05112878, 85.05112878), position.x());
    const auto bearing = renderer.getAzimuth();
    const auto ahead = OsmAnd::Utilities::rhumbDestinationPoint(origin, distance, -bearing);
    const auto start = OsmAnd::Utilities::convertLatLonTo31(origin);
    const auto end = OsmAnd::Utilities::convertLatLonTo31(
        {std::clamp(ahead.latitude, -85.05112878, 85.05112878), ahead.longitude});
    const auto height = [&renderer](const OsmAnd::PointI &point) {
        const auto meters = renderer.getHeightOfLocation(point);
        return std::isfinite(meters) && meters > -20000.0f ? meters : 0.0f;
    };
    const auto zoom = renderer.getZoom();
    const auto expected = renderer.getSurfaceZoomAfterPinchWithParams(
        start, zoom, bearing, start, height(start), {size.width() / 2, size.height() / 2},
        end, height(end), {size.width() / 2, size.height() / 3});
    if (!std::isfinite(expected) || expected < 0)
        return;
    const auto target = std::clamp(expected, renderer.getMinZoomLevel(), renderer.getMaxZoomLevel());
    if (std::abs(target - zoom) < 0.15f)
        return;
    if (!m_target)
        m_frame.start();
    m_target = target;
}

bool AutoZoom::advance(OsmAnd::IMapRenderer &renderer)
{
    if (!m_target)
        return false;
    const auto zoom = renderer.getZoom();
    const auto remaining = *m_target - zoom;
    // Android's speed zoom uses a constant rate of one zoom level per ten seconds.
    const auto step = m_frame.restart() * 0.0001f;
    if (std::abs(remaining) <= step) {
        renderer.setZoom(*m_target);
        m_target.reset();
    } else {
        renderer.setZoom(zoom + std::copysign(step, remaining));
        return true;
    }
    return false;
}
