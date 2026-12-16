#pragma once

#include "offline-maps/MapDownloads.h"

#include <memory>

namespace OsmAnd {
class IMapRenderer;
class PolygonsCollection;
}

// Render-thread snapshot and polygon provider for downloaded regions.
class DownloadedRegionRenderer
{
public:
    void synchronize(quint64 revision, bool visible, const MapDownloads *downloads);
    void updateIfPending(OsmAnd::IMapRenderer &renderer);

private:
    std::shared_ptr<OsmAnd::PolygonsCollection> m_polygons;
    QList<MapDownloads::DownloadedRegion> m_items;
    quint64 m_revision = 0;
    bool m_pending = false;
    int m_uploadFrames = 0;
};
