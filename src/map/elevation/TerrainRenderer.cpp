#include <OsmAndCore/QtExtensions.h>

#include "TerrainRenderer.h"

#include <QDir>
#include <QFile>

#include <OsmAndCore/GeoTiffCollection.h>
#include <OsmAndCore/Map/HeightRasterMapLayerProvider.h>
#include <OsmAndCore/Map/HillshadeRasterMapLayerProvider.h>
#include <OsmAndCore/Map/IMapRenderer.h>
#include <OsmAndCore/Map/SlopeRasterMapLayerProvider.h>

#include <utility>

namespace MapViewPrivate {
namespace {
constexpr int terrainLayer = 2;

template<typename Provider, typename... Palette>
std::shared_ptr<OsmAnd::IRasterMapLayerProvider> terrainProvider(
    const std::shared_ptr<const OsmAnd::GeoTiffCollection> &collection,
    int minimumZoom, int maximumZoom, const Palette &...palette)
{
    auto provider = std::make_shared<Provider>(collection, palette...);
    provider->setMinVisibleZoom(OsmAnd::ZoomLevel(minimumZoom));
    provider->setMaxVisibleZoom(OsmAnd::ZoomLevel(maximumZoom));
    return provider;
}
}

void TerrainRenderer::synchronize(const TerrainSnapshot &snapshot)
{
    if (m_snapshot.files != snapshot.files || m_snapshot.mode != snapshot.mode
        || m_snapshot.opacity != snapshot.opacity
        || m_snapshot.paletteFiles != snapshot.paletteFiles
        || m_snapshot.paletteRevision != snapshot.paletteRevision
        || m_snapshot.minimumZoom != snapshot.minimumZoom
        || m_snapshot.maximumZoom != snapshot.maximumZoom) {
        m_sourcesChanged |= m_snapshot.files != snapshot.files;
        if (m_snapshot.minimumZoom != snapshot.minimumZoom
            || m_snapshot.maximumZoom != snapshot.maximumZoom)
            m_providers.clear();
        if (m_snapshot.paletteFiles != snapshot.paletteFiles
            || m_snapshot.paletteRevision != snapshot.paletteRevision) {
            m_providers.remove(m_snapshot.mode);
            m_providers.remove(snapshot.mode);
        }
        m_snapshot = snapshot;
        m_pending = true;
    }
}

void TerrainRenderer::reset(OsmAnd::IMapRenderer &renderer)
{
    renderer.resetMapLayerProvider(terrainLayer);
}

void TerrainRenderer::updateIfPending(OsmAnd::IMapRenderer &renderer)
{
    if (std::exchange(m_pending, false))
        updateTerrainLayer(renderer);
}

void TerrainRenderer::updateTerrainLayer(OsmAnd::IMapRenderer &renderer)
{
    if (std::exchange(m_sourcesChanged, false)) {
        m_providers.clear();
        m_collection = std::make_shared<OsmAnd::GeoTiffCollection>(false);
        for (const auto &file : m_snapshot.files)
            m_collection->addFile(file.toLocalFile());
    }
    if (m_snapshot.mode == MapView::NoTerrain || m_snapshot.files.isEmpty()) {
        renderer.resetMapLayerProvider(terrainLayer);
        return;
    }

    auto &provider = m_providers[m_snapshot.mode];
    if (!provider) {
        // Native GDAL color relief reads the same palette files as Android.
        if (!m_palettes) {
            auto directory = std::make_unique<QTemporaryDir>();
            const QDir resources(QStringLiteral(":/terrain"));
            if (!directory->isValid())
                return;
            for (const auto &name : resources.entryList(QDir::Files)) {
                if (!QFile::copy(resources.filePath(name), directory->filePath(name)))
                    return;
            }
            m_palettes = std::move(directory);
        }
        const auto paletteFile = [this](qsizetype index, const QString &fallback) {
            return m_snapshot.paletteFiles.isEmpty()
                ? m_palettes->filePath(fallback) : m_snapshot.paletteFiles.at(index);
        };
        switch (m_snapshot.mode) {
        case MapView::Hillshade:
            provider = terrainProvider<OsmAnd::HillshadeRasterMapLayerProvider>(m_collection,
                m_snapshot.minimumZoom, m_snapshot.maximumZoom,
                paletteFile(0, QStringLiteral("hillshade_main_default.txt")),
                paletteFile(1, QStringLiteral("hillshade_color_default.txt")));
            break;
        case MapView::Slope:
            provider = terrainProvider<OsmAnd::SlopeRasterMapLayerProvider>(m_collection,
                m_snapshot.minimumZoom, m_snapshot.maximumZoom,
                paletteFile(0, QStringLiteral("slope_default.txt")));
            break;
        case MapView::Altitude:
            provider = terrainProvider<OsmAnd::HeightRasterMapLayerProvider>(m_collection,
                m_snapshot.minimumZoom, m_snapshot.maximumZoom,
                paletteFile(0, QStringLiteral("height_altitude_default.txt")));
            break;
        case MapView::NoTerrain:
            return;
        }
    }
    renderer.setMapLayerProvider(terrainLayer, provider);
    renderer.setMapLayerConfiguration(terrainLayer,
        OsmAnd::MapLayerConfiguration().setOpacityFactor(m_snapshot.opacity / 100.0f));
}

}
