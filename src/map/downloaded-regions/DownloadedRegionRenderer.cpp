#include <OsmAndCore/QtExtensions.h>

#include "DownloadedRegionRenderer.h"

#include <OsmAndCore/Map/IMapRenderer.h>
#include <OsmAndCore/Map/PolygonBuilder.h>
#include <OsmAndCore/Map/PolygonsCollection.h>

#include <utility>

namespace {
class RegionPolygons final : public OsmAnd::PolygonsCollection
{
public:
    using PolygonsCollection::PolygonsCollection;

    bool obtainData(const OsmAnd::IMapDataProvider::Request &request,
                    std::shared_ptr<OsmAnd::IMapDataProvider::Data> &data,
                    std::shared_ptr<OsmAnd::Metric> *metric) override
    {
        if (!PolygonsCollection::obtainData(request, data, metric))
            return false;
        if (data) {
            const auto keyed = std::static_pointer_cast<OsmAnd::IMapKeyedSymbolsProvider::Data>(data);
            if (const auto group = std::static_pointer_cast<OsmAnd::Polygon::SymbolsGroup>(keyed->symbolsGroup))
                group->uploadPending = uploaded;
        }
        return true;
    }

    const std::shared_ptr<std::atomic_bool> uploaded = std::make_shared<std::atomic_bool>(false);
};
}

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
    if (!std::exchange(m_pending, false)) {
        // A layout at provider registration can precede the GPU upload.
        // Coalesce uploads until the first quiet frame, bounded for long bursts.
        if (m_polygons && std::static_pointer_cast<RegionPolygons>(m_polygons)->uploaded->exchange(false)
            && ++m_uploadFrames < 8) {
            renderer.forcedFrameInvalidate();
        } else if (std::exchange(m_uploadFrames, 0)) {
            renderer.setUpdateSymbols(true);
        }
        return;
    }
    m_uploadFrames = 0;
    if (m_polygons) {
        renderer.removeSymbolsProvider(m_polygons);
        m_polygons.reset();
    }
    if (m_items.isEmpty())
        return;

    m_polygons = std::make_shared<RegionPolygons>(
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
