#include <OsmAndCore/QtExtensions.h>

#include "LocationRenderer.h"
#include "map/marker-artwork/MarkerArtwork.h"
#include <OsmAndCore/Map/IMapRenderer.h>
#include <OsmAndCore/Map/MapMarkerBuilder.h>
#include <OsmAndCore/Map/MapMarkersCollection.h>
#include <OsmAndCore/Utilities.h>
#include <algorithm>
#include <utility>

void LocationRenderer::synchronize(const QGeoPositionInfo &fix, const QGeoPositionInfo &rawFix,
                                   bool routing, bool snapped, bool fresh, int radiusOption,
                                   int viewAngleOption, bool compassUp, double heading)
{
    if (m_snapped != snapped || m_fix != fix) {
        m_snapped = snapped;
        m_fix = fix;
        m_pending = true;
    }
    const bool moving = m_bearing.update(rawFix, routing, snapped, fresh);
    const bool showHeading = fix.isValid()
        && LocationRadius::viewAngleVisible(viewAngleOption, moving, snapped, fresh, compassUp, heading);
    if (m_showHeading != showHeading || (showHeading && m_heading != heading)) {
        m_showHeading = showHeading;
        if (showHeading)
            m_heading = heading;
        m_pending = true;
    }
    if (m_radiusOption != radiusOption || m_moving != moving) {
        m_radiusOption = radiusOption;
        m_moving = moving;
        m_pending = true;
    }
}

void LocationRenderer::update(OsmAnd::IMapRenderer &renderer, qreal scale)
{
    if (!std::exchange(m_pending, false))
        return;
    if (!m_fix.isValid()) {
        m_bearing.reset();
        renderer.setMyLocationRadiusInMeters(0);
        renderer.setMyDirectionRadius(0);
        if (m_markers) {
            renderer.removeSymbolsProvider(m_markers);
            m_markers.reset();
            m_marker.reset();
        }
        return;
    }

    const auto coordinate = m_fix.coordinate();
    const auto point = OsmAnd::Utilities::convertLatLonTo31(
        {std::clamp(coordinate.latitude(), -85.05112878, 85.05112878), coordinate.longitude()});
    if (!m_markers) {
        m_markers = std::make_shared<OsmAnd::MapMarkersCollection>();
        m_marker = OsmAnd::MapMarkerBuilder()
            .setPosition(point)
            .setBaseOrder(-200000)
            .setPinIcon(MarkerArtwork::locationDot(scale))
            .setPinIconVerticalAlignment(OsmAnd::MapMarker::CenterVertical)
            .setPinIconHorisontalAlignment(OsmAnd::MapMarker::CenterHorizontal)
            .setIsAccuracyCircleSupported(true)
            .setAccuracyCircleBaseColor({0.15f, 0.47f, 0.90f})
            .buildAndAddToCollection(m_markers);
        renderer.addSymbolsProvider(m_markers);
    }
    m_marker->setPosition(point);
    const auto accuracy = m_fix.attribute(QGeoPositionInfo::HorizontalAccuracy);
    const bool hasAccuracy = LocationRadius::visible(m_radiusOption, m_moving, m_snapped, accuracy);
    renderer.setMyLocation31(point);
    renderer.setMyLocationColor(OsmAnd::FColorARGB(0.2f, 0.15f, 0.47f, 0.90f));
    renderer.setMyLocationRadiusInMeters(hasAccuracy ? accuracy : 0);
    renderer.setMyDirection(m_showHeading ? float(m_heading) : 0);
    renderer.setMyDirectionRadius(m_showHeading ? float(38 * scale) : 0);
    m_marker->setIsAccuracyCircleVisible(hasAccuracy);
    if (hasAccuracy)
        m_marker->setAccuracyCircleRadius(accuracy);
}
