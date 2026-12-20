#pragma once

#include "NativeSymbolMatcher.h"
#include "PoiOverlayConfiguration.h"

namespace OsmAnd {
class AmenitySymbolsProvider;
class IObfsCollection;
class TransportStopSymbolsProvider;
}

// Render-thread ownership of native POI and transport-stop providers.
class MapPoiOverlayRenderer
{
public:
    void synchronize(const PoiOverlayConfiguration &configuration, const MapSearch &search);
    void invalidateStops() { m_stopPending = true; }
    void invalidateMap() { m_poiPending = true; m_stopPending = true; }
    void updatePoi(OsmAnd::IMapRenderer &renderer,
                   const std::shared_ptr<const OsmAnd::IObfsCollection> &collection, qreal scale);
    void updateStops(OsmAnd::IMapRenderer &renderer,
                     const std::shared_ptr<const OsmAnd::IObfsCollection> &collection,
                     qreal scale, bool night, bool enabled);
    void clearMap(OsmAnd::IMapRenderer *renderer);
    NativeSymbolMatcher::Winner nearest(OsmAnd::IMapRenderer &renderer,
                                       const OsmAnd::PointI &point, qreal scale) const;

private:
    PoiOverlayConfiguration::Snapshot m_snapshot;
    std::shared_ptr<OsmAnd::AmenitySymbolsProvider> m_poiSymbols;
    std::shared_ptr<OsmAnd::TransportStopSymbolsProvider> m_stopOverlay;
    bool m_poiPending = false;
    bool m_stopPending = false;
};
