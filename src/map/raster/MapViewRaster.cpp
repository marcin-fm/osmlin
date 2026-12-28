#include <OsmAndCore/QtExtensions.h>

#include "map/MapView.h"
#include "map/open/MapOpenRequests.h"
#include "map/LocalRasterSource.h"
#include "map/raster/RasterSourceSelection.h"

#include <algorithm>

MapView::MapSource MapView::mapSource() const
{
    return m_rasterSelection->mapSource();
}

void MapView::setMapSource(MapSource source)
{
    m_rasterSelection->setMapSource(source);
}

void MapView::setRasterLayersEnabled(bool enabled)
{
    if (m_rasterLayersEnabled == enabled)
        return;
    m_rasterLayersEnabled = enabled;
    update();
    emit rasterLayersEnabledChanged();
}

QString MapView::localBaseTitle() const
{
    return m_rasterSelection->localTitle(BaseRaster);
}

QString MapView::localOverlayTitle() const
{
    return m_rasterSelection->localTitle(OverlayRaster);
}

QString MapView::localUnderlayTitle() const
{
    return m_rasterSelection->localTitle(UnderlayRaster);
}

QUrl MapView::localRasterSource(RasterRole role) const
{
    return m_rasterSelection->localRasterSource(role);
}

bool MapView::setLocalRasterSource(RasterRole role, const QUrl &path)
{
    return m_rasterSelection->setLocalRasterSource(role, path);
}

QVariantList MapView::pluginRasterSources() const
{
    return m_rasterSelection->pluginRasterSources();
}

QUrl MapView::suspendedPluginRasterSource(RasterRole role) const
{
    return m_rasterSelection->suspendedPluginRasterSource(role);
}

bool MapView::suspendedPluginBaseActive() const
{
    return m_rasterSelection->suspendedPluginBaseActive();
}

void MapView::restoreSuspendedPluginRasterSource(RasterRole role, const QUrl &url, bool baseActive)
{
    m_rasterSelection->restoreSuspendedPluginRasterSource(role, url, baseActive);
}

void MapView::setPluginRasterSources(const QString &owner, const QVariantList &sources)
{
    m_rasterSelection->setPluginRasterSources(owner, sources);
}

void MapView::discardMissingPluginRasterSources(const QString &owner)
{
    m_rasterSelection->discardMissingPluginRasterSources(owner);
}

QString MapView::onlineBaseTitle() const
{
    return m_rasterSelection->onlineTitle(BaseRaster);
}

QString MapView::onlineOverlayTitle() const
{
    return m_rasterSelection->onlineTitle(OverlayRaster);
}

QString MapView::onlineUnderlayTitle() const
{
    return m_rasterSelection->onlineTitle(UnderlayRaster);
}

QString MapView::onlineRasterSource(RasterRole role) const
{
    return m_rasterSelection->onlineRasterSource(role);
}

bool MapView::setOnlineRasterSource(RasterRole role, OnlineRasterSources *catalog, const QString &name)
{
    return m_rasterSelection->setOnlineRasterSource(role, catalog, name);
}

void MapView::setRasterLayers(const RasterLayers &layers)
{
    if (layers == m_rasterLayers)
        return;
    m_rasterLayers = layers;
    update();
    emit rasterLayersChanged();
}

void MapView::setRasterOverlay(bool enabled)
{
    auto layers = m_rasterLayers;
    layers.overlay = enabled;
    setRasterLayers(layers);
}

void MapView::setRasterUnderlay(bool enabled)
{
    auto layers = m_rasterLayers;
    layers.underlay = enabled;
    setRasterLayers(layers);
    if (enabled && !m_mapAvailable && m_openRequests->canRestoreRaster()) {
        if (const auto &underlay = m_rasterSelection->localProviders()[UnderlayRaster]) {
            if (underlay->initialZoom() > 0)
                restoreMaps(openedMaps(), underlay->center(), underlay->initialZoom());
            else
                restoreMaps(openedMaps(), m_center, m_zoom > 0 ? m_zoom : std::max(1, int(underlay->getMinZoom())));
        }
    }
}

void MapView::setOverlayOpacity(int opacity)
{
    auto layers = m_rasterLayers;
    layers.overlayOpacity = std::clamp(opacity, 0, 255);
    setRasterLayers(layers);
}

void MapView::setVectorOpacity(int opacity)
{
    auto layers = m_rasterLayers;
    layers.vectorOpacity = std::clamp(opacity, 0, 255);
    setRasterLayers(layers);
}

void MapView::setUnderlayPolygons(bool enabled)
{
    auto layers = m_rasterLayers;
    layers.showPolygons = enabled;
    setRasterLayers(layers);
}
