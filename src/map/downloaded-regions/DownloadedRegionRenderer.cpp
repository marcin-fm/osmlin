#include <OsmAndCore/QtExtensions.h>

#include "DownloadedRegionRenderer.h"

#include <OsmAndCore/Map/IMapRenderer.h>
#include <OsmAndCore/Map/PolygonBuilder.h>
#include <OsmAndCore/Map/PolygonsCollection.h>

#include <utility>

void DownloadedRegionRenderer::synchronize(quint64 revision, bool visible, const MapDownloads *downloads)
{
    if (m_revision != revision) {
        m_revision = revision;
        m_items = visible && downloads
            ? downloads->downloadedRegions() : QList<MapDownloads::DownloadedRegion>();
        m_pending = true;
    }
}

void DownloadedRegionRenderer::updateIfPending(OsmAnd::IMapRenderer &renderer)
{
    if (!std::exchange(m_pending, false))
        return;
    if (m_polygons) {
        renderer.removeSymbolsProvider(m_polygons);
        m_polygons.reset();
    }
    if (m_items.isEmpty())
        return;

    m_polygons = std::make_shared<OsmAnd::PolygonsCollection>(
        OsmAnd::ZoomLevel4, OsmAnd::ZoomLevel7);
    int polygonId = 0;
    for (const auto &region : std::as_const(m_items)) {
        using Region = MapDownloads::DownloadedRegion;
        const auto color = OsmAnd::FColorARGB(
            region.state == Region::Installed ? 0x403aa652u
            : region.state == Region::UpdateAvailable ? 0x40d99427u : 0x4071869bu);
        for (const auto &boundary : region.boundaries) {
            QVector<OsmAnd::PointI> points;
            points.reserve(boundary.size());
            for (const auto &point : boundary)
                points.append(OsmAnd::PointI(point.x(), point.y()));
            if (points.size() < 3)
                continue;
            OsmAnd::PolygonBuilder()
                .setPolygonId(polygonId++)
                .setBaseOrder(-10000)
                .setPoints(points)
                .setFillColor(color)
                .buildAndAddToCollection(m_polygons);
        }
    }
    renderer.addSymbolsProvider(m_polygons, true);
}
