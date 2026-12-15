#pragma once

#include "map/MapView.h"

class LocalRasterSource;

namespace OsmAnd {
class OnlineRasterMapLayerProvider;
}

class RasterSourceSelection
{
public:
    explicit RasterSourceSelection(MapView &view) : m_view(view) {}

    MapView::MapSource mapSource() const;
    void setMapSource(MapView::MapSource source);
    QString localTitle(MapView::RasterRole role) const;
    QUrl localRasterSource(MapView::RasterRole role) const;
    bool setLocalRasterSource(MapView::RasterRole role, const QUrl &path);
    QVariantList pluginRasterSources() const;
    QUrl suspendedPluginRasterSource(MapView::RasterRole role) const;
    bool suspendedPluginBaseActive() const;
    void restoreSuspendedPluginRasterSource(MapView::RasterRole role, const QUrl &url, bool baseActive);
    void setPluginRasterSources(const QString &owner, const QVariantList &sources);
    void discardMissingPluginRasterSources(const QString &owner);
    QString onlineTitle(MapView::RasterRole role) const;
    QString onlineRasterSource(MapView::RasterRole role) const;
    bool setOnlineRasterSource(MapView::RasterRole role, OnlineRasterSources *catalog, const QString &name);

    const auto &localProviders() const { return m_localRasterSources; }
    const auto &onlineProviders() const { return m_onlineRasterSources; }

private:
    MapView::MapSource m_mapSource = MapView::OfflineVector;
    std::array<std::shared_ptr<LocalRasterSource>, MapView::UnderlayRaster + 1> m_localRasterSources;
    std::array<std::shared_ptr<OsmAnd::OnlineRasterMapLayerProvider>, MapView::UnderlayRaster + 1> m_onlineRasterSources;
    MapView &m_view;
    std::array<QUrl, MapView::UnderlayRaster + 1> m_localRasterIdentities;
    std::array<QUrl, MapView::UnderlayRaster + 1> m_suspendedPluginRasterIdentities;
    bool m_suspendedPluginBaseActive = false;
    QMap<QString, QVariantList> m_pluginRasterSources;
    std::array<QString, MapView::UnderlayRaster + 1> m_onlineRasterNames;
};
