#pragma once

#include "map/MapView.h"

#include <QHash>
#include <QTemporaryDir>

#include <memory>

namespace OsmAnd {
class GeoTiffCollection;
class IMapRenderer;
class IRasterMapLayerProvider;
}

namespace MapViewPrivate {

struct TerrainSnapshot {
    QList<QUrl> files;
    MapView::TerrainMode mode = MapView::NoTerrain;
    int opacity = 100;
    QStringList paletteFiles;
    quint64 paletteRevision = 0;
    int minimumZoom = MapView::TerrainMinimumZoom;
    int maximumZoom = MapView::TerrainDefaultMaximumZoom;
};

class TerrainRenderer
{
public:
    void synchronize(const TerrainSnapshot &snapshot);
    void invalidate() { m_pending = true; }
    void reset(OsmAnd::IMapRenderer &renderer);
    void updateIfPending(OsmAnd::IMapRenderer &renderer);

private:
    void updateTerrainLayer(OsmAnd::IMapRenderer &renderer);

    TerrainSnapshot m_snapshot;
    bool m_pending = false;
    bool m_sourcesChanged = false;
    std::unique_ptr<QTemporaryDir> m_palettes;
    std::shared_ptr<OsmAnd::GeoTiffCollection> m_collection;
    QHash<MapView::TerrainMode, std::shared_ptr<OsmAnd::IRasterMapLayerProvider>> m_providers;
};

}
