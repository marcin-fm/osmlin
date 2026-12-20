#include "MapPoiOverlayRenderer.h"

#include "PoiOverlayFilter.h"
#include "map/overlay-icons/OverlayIconProviders.h"
#include "map/render-support/MapRenderPrimitives.h"

#include <OsmAndCore/Map/AmenitySymbolsProvider.h>
#include <OsmAndCore/Map/TransportStopSymbolsProvider.h>
#include <QtMath>
#include <utility>

void MapPoiOverlayRenderer::synchronize(const PoiOverlayConfiguration &configuration, const MapSearch &search)
{
    if (configuration.synchronize(m_snapshot, search))
        m_poiPending = true;
}

void MapPoiOverlayRenderer::updatePoi(OsmAnd::IMapRenderer &renderer,
                                     const std::shared_ptr<const OsmAnd::IObfsCollection> &collection,
                                     qreal scale)
{
    if (!std::exchange(m_poiPending, false))
        return;
    MapRenderPrimitives::removeSymbolsProvider(renderer, m_poiSymbols);
    if (!collection || (m_snapshot.categories.isEmpty() && m_snapshot.queries.isEmpty()))
        return;

    QHash<QString, QStringList> categories;
    for (const auto &category : m_snapshot.categories)
        categories.insert(category, {});
    for (const auto &query : m_snapshot.queries) {
        for (auto it = query.categories.cbegin(); it != query.categories.cend(); ++it)
            categories.insert(it.key(), {});
    }
    const auto icons = std::make_shared<PoiIcons>(scale, m_snapshot.showLabels);
    const auto filter = PoiOverlayFilter::make(m_snapshot.categories, m_snapshot.languages, m_snapshot.queries);
    m_poiSymbols = std::make_shared<OsmAnd::AmenitySymbolsProvider>(
        collection, scale, qRound(256 * scale), &categories, filter, icons, -10000);
    renderer.addSymbolsProvider(m_poiSymbols);
}

void MapPoiOverlayRenderer::updateStops(OsmAnd::IMapRenderer &renderer,
                                       const std::shared_ptr<const OsmAnd::IObfsCollection> &collection,
                                       qreal scale, bool night, bool enabled)
{
    if (!std::exchange(m_stopPending, false))
        return;
    MapRenderPrimitives::removeSymbolsProvider(renderer, m_stopOverlay);
    if (!collection || !enabled)
        return;
    m_stopOverlay = std::make_shared<OsmAnd::TransportStopSymbolsProvider>(
        collection, -105000, nullptr, std::make_shared<TransportStopIcons>(scale, night));
    renderer.addSymbolsProvider(m_stopOverlay);
}

void MapPoiOverlayRenderer::clearMap(OsmAnd::IMapRenderer *renderer)
{
    if (renderer) {
        if (m_poiSymbols)
            renderer->removeSymbolsProvider(m_poiSymbols);
        if (m_stopOverlay)
            renderer->removeSymbolsProvider(m_stopOverlay);
    }
    m_poiSymbols.reset();
    m_stopOverlay.reset();
}

NativeSymbolMatcher::Winner MapPoiOverlayRenderer::nearest(
    OsmAnd::IMapRenderer &renderer, const OsmAnd::PointI &point, qreal scale) const
{
    if (!m_poiSymbols && !m_stopOverlay)
        return {};
    return NativeSymbolMatcher::nearest(renderer, point, scale, bool(m_stopOverlay),
                                        m_snapshot.categories, m_snapshot.queries);
}
