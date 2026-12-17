#include <OsmAndCore/QtExtensions.h>

#include "RouteRenderer.h"
#include "RouteLineStyle.h"
#include "map/marker-artwork/MarkerArtwork.h"
#include "map/render-support/MapRenderPrimitives.h"

#include <OsmAndCore/Map/MapStylesCollection.h>
#include <OsmAndCore/Map/VectorLinesCollection.h>
#include <utility>

using namespace MapRenderPrimitives;
using namespace MarkerArtwork;

void RouteRenderer::synchronize(quint64 revision, const QList<QPointF> &route,
                                const QList<RouteProvider::TransitLeg> &legs)
{
    m_revision = revision;
    m_route = route;
    m_legs = legs;
    m_pending = true;
}

void RouteRenderer::invalidate()
{
    m_pending |= !m_route.isEmpty() || !m_legs.isEmpty();
}

void RouteRenderer::update(OsmAnd::IMapRenderer &renderer, int zoom, qreal scale,
                           const std::shared_ptr<const OsmAnd::ResolvedMapStyle> &style, bool night)
{
    if (!std::exchange(m_pending, false) && (zoom == m_zoom || (m_route.isEmpty() && m_legs.isEmpty())))
        return;
    m_zoom = zoom;
    removeSymbolsProvider(renderer, m_lines);
    removeSymbolsProvider(renderer, m_stops);
    if (m_route.size() < 2 && m_legs.isEmpty())
        return;

    m_lines = std::make_shared<OsmAnd::VectorLinesCollection>();
    if (m_route.size() >= 2) {
        const auto color = RouteLineStyle::routeColor(style, night, zoom);
        addLine(scale, m_lines, m_route, color, 0, 6, -100000);
    }
    if (!m_legs.isEmpty())
        m_stops = std::make_shared<OsmAnd::MapMarkersCollection>();
    int order = -100000;
    int markerId = 0;
    for (const auto &leg : std::as_const(m_legs)) {
        const auto [color, width] = RouteLineStyle::transit(style, night, zoom, leg);
        for (const auto &path : leg.paths)
            addLine(scale, m_lines, path, color, 0, width, order++, leg.walking());
        if (leg.stopLocations.isEmpty())
            continue;
        const auto endpoint = transitStopIcon(scale, night, color, true);
        const auto intermediate = transitStopIcon(scale, night, color, false);
        for (qsizetype i = 0; i < leg.stopLocations.size(); ++i) {
            const auto &point = leg.stopLocations.at(i);
            const bool terminal = i == 0 || i + 1 == leg.stopLocations.size();
            OsmAnd::MapMarkerBuilder()
                .setMarkerId(markerId++)
                .setPosition(OsmAnd::Utilities::convertLatLonTo31({point.y(), point.x()}))
                .setBaseOrder(terminal ? -102000 : -101500)
                .setPinIcon(terminal ? endpoint : intermediate)
                .setPinIconVerticalAlignment(OsmAnd::MapMarker::CenterVertical)
                .setPinIconHorisontalAlignment(OsmAnd::MapMarker::CenterHorizontal)
                .buildAndAddToCollection(m_stops);
        }
    }
    renderer.addSymbolsProvider(m_lines);
    if (m_stops)
        renderer.addSymbolsProvider(m_stops, true);
}
