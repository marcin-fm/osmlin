#pragma once

#include "map/raster/RasterSourceSelection.h"
#include "map/raster/RasterLayers.h"

namespace OsmAnd {
class IMapRenderer;
class IRasterMapLayerProvider;
}

// Render-thread snapshot and ownership of the built-in fallback provider.
class RasterLayerRenderer
{
public:
    bool synchronize(const RasterSourceSelection &selection, const MapView &view, bool rendererExists);
    bool hasRasterLayer() const;
    MapView::MapSource mapSource() const { return m_mapSource; }
    const RasterLayers &layers() const { return m_layers; }
    std::shared_ptr<OsmAnd::IRasterMapLayerProvider> baseProvider() const;
    void update(OsmAnd::IMapRenderer &renderer);
    void reset(OsmAnd::IMapRenderer *renderer);
    void updateIfPending(OsmAnd::IMapRenderer *renderer);

private:
    MapView::MapSource m_mapSource = MapView::OfflineVector;
    std::array<std::shared_ptr<LocalRasterSource>, MapView::UnderlayRaster + 1> m_local;
    std::array<std::shared_ptr<OsmAnd::OnlineRasterMapLayerProvider>, MapView::UnderlayRaster + 1> m_online;
    RasterLayers m_layers;
    std::shared_ptr<OsmAnd::OnlineRasterMapLayerProvider> m_fallback;
    bool m_pending = false;
};
