#include <OsmAndCore/QtExtensions.h>

#include "RasterLayerRenderer.h"

#include "map/LocalRasterSource.h"

#include <QDir>
#include <QStandardPaths>

#include <OsmAndCore/Map/IMapRenderer.h>
#include <OsmAndCore/Map/OnlineRasterMapLayerProvider.h>
#include <OsmAndCore/Map/OnlineTileSources.h>

#include <utility>

bool RasterLayerRenderer::synchronize(const RasterSourceSelection &selection,
                                      const MapView &view, bool rendererExists)
{
    bool stylePending = false;
    const auto layers = view.m_rasterLayersEnabled ? view.m_rasterLayers : MapView::RasterLayers{};
    if (m_local != selection.localProviders()) {
        stylePending |= m_local[MapView::BaseRaster] != selection.localProviders()[MapView::BaseRaster];
        m_local = selection.localProviders();
        m_pending = true;
    }
    if (m_online != selection.onlineProviders()) {
        stylePending |= m_online[MapView::BaseRaster] != selection.onlineProviders()[MapView::BaseRaster];
        m_online = selection.onlineProviders();
        m_pending = true;
    }
    if (m_mapSource != selection.mapSource()) {
        m_mapSource = selection.mapSource();
        stylePending = true;
    }
    if (!(m_layers == layers)) {
        stylePending |= m_layers.underlay != layers.underlay || m_layers.showPolygons != layers.showPolygons;
        stylePending |= m_layers.overlay != layers.overlay && !rendererExists;
        m_layers = layers;
        m_pending = true;
    }
    return stylePending;
}

bool RasterLayerRenderer::hasRasterLayer() const
{
    return m_mapSource != MapView::OfflineVector || m_layers.underlay || m_layers.overlay;
}

std::shared_ptr<OsmAnd::IRasterMapLayerProvider> RasterLayerRenderer::baseProvider() const
{
    if (m_mapSource == MapView::OsmAndHd)
        return m_fallback;
    if (m_mapSource == MapView::LocalRaster)
        return m_local[MapView::BaseRaster];
    if (m_mapSource == MapView::OnlineRaster)
        return m_online[MapView::BaseRaster];
    return {};
}

void RasterLayerRenderer::update(OsmAnd::IMapRenderer &renderer)
{
    const bool overlay = m_layers.overlay;
    const bool underlay = m_layers.underlay;
    const bool needsOnline = m_mapSource == MapView::OsmAndHd
        || (overlay && !m_local[MapView::OverlayRaster] && !m_online[MapView::OverlayRaster])
        || (underlay && !m_local[MapView::UnderlayRaster] && !m_online[MapView::UnderlayRaster]);
    if (needsOnline && !m_fallback) {
        const auto source = OsmAnd::OnlineTileSources::getBuiltIn()->getSourceByName(
            OsmAnd::OnlineTileSources::BuiltInOsmAndHD);
        m_fallback = std::make_shared<OsmAnd::OnlineRasterMapLayerProvider>(source);
        m_fallback->setLocalCachePath(
            QDir(QStandardPaths::writableLocation(QStandardPaths::CacheLocation))
                .filePath(QStringLiteral("tiles")));
    }
    const auto layer = [this](MapView::RasterRole role) -> std::shared_ptr<OsmAnd::IRasterMapLayerProvider> {
        if (m_local[role])
            return m_local[role];
        if (m_online[role])
            return m_online[role];
        return m_fallback;
    };
    if (underlay)
        renderer.setMapLayerProvider(-1, layer(MapView::UnderlayRaster));
    else
        renderer.resetMapLayerProvider(-1);
    if (overlay)
        renderer.setMapLayerProvider(1, layer(MapView::OverlayRaster));
    else
        renderer.resetMapLayerProvider(1);
    renderer.setMapLayerConfiguration(0, OsmAnd::MapLayerConfiguration().setOpacityFactor(
        underlay ? m_layers.vectorOpacity / 255.0f
                 : overlay ? (255 - m_layers.overlayOpacity) / 255.0f : 1.0f));
    renderer.setMapLayerConfiguration(1, OsmAnd::MapLayerConfiguration().setOpacityFactor(
        m_layers.overlayOpacity / 255.0f));
    if (!needsOnline)
        m_fallback.reset();
    m_pending = false;
}

void RasterLayerRenderer::reset(OsmAnd::IMapRenderer *renderer)
{
    if (renderer) {
        renderer->resetMapLayerProvider(-1);
        renderer->resetMapLayerProvider(0);
        renderer->resetMapLayerProvider(1);
    }
    m_fallback.reset();
}

void RasterLayerRenderer::updateIfPending(OsmAnd::IMapRenderer *renderer)
{
    if (std::exchange(m_pending, false) && renderer)
        update(*renderer);
}
