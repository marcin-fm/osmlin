#include <OsmAndCore/QtExtensions.h>

#include "StreetImageryRenderer.h"
#include "StreetImageryLayer.h"
#include "map/render-support/MapRenderPrimitives.h"
#include "map/marker-artwork/MarkerArtwork.h"

#include <OsmAndCore/Map/VectorLinesCollection.h>

using namespace MapRenderPrimitives;

StreetImageryRenderer::StreetImageryRenderer(Provider provider)
    : m_sequenceZoom(provider == Provider::Panoramax ? Panoramax::SequenceZoom : Mapillary::SequenceZoom)
    , m_pictureZoom(provider == Provider::Panoramax ? Panoramax::PictureZoom : Mapillary::ImageDisplayZoom)
    , m_color(provider == Provider::Panoramax ? 0xff54278f : 0xff05cb63)
{
}

void StreetImageryRenderer::synchronize(quint64 revision, const StreetImageryLayer *layer)
{
    if (m_revision == revision)
        return;
    m_revision = revision;
    m_features = layer ? layer->features() : StreetImagery::Tile{};
    m_pending = true;
}

void StreetImageryRenderer::update(OsmAnd::IMapRenderer &renderer, int zoom, qreal scale)
{
    const bool sameSourceZoom = (zoom >= m_sequenceZoom) == (m_zoom >= m_sequenceZoom)
        && (zoom >= m_pictureZoom) == (m_zoom >= m_pictureZoom);
    m_zoom = zoom;
    if (sameSourceZoom && !m_pending)
        return;
    m_pending = false;
    removeSymbolsProvider(renderer, m_lines);
    removeSymbolsProvider(renderer, m_pins);
    if (zoom < m_sequenceZoom)
        return;

    if (!m_features.sequences.isEmpty()) {
        m_lines = std::make_shared<OsmAnd::VectorLinesCollection>();
        int order = -85000;
        for (const auto &sequence : m_features.sequences) {
            QList<QPointF> path;
            path.reserve(sequence.path.size());
            for (const auto &coordinate : sequence.path)
                path.append({coordinate.longitude(), coordinate.latitude()});
            addLine(scale, m_lines, path, m_color, 0, 3, order++);
        }
        renderer.addSymbolsProvider(m_lines);
    }
    if (zoom < m_pictureZoom || m_features.pictures.isEmpty())
        return;
    m_pins = std::make_shared<OsmAnd::MapMarkersCollection>();
    const auto icon = MarkerArtwork::placePin(scale, QColor::fromRgba(m_color));
    int markerId = 0;
    for (const auto &picture : m_features.pictures) {
        OsmAnd::MapMarkerBuilder builder;
        anchorPlacePin(builder, scale);
        builder.setMarkerId(markerId++).setPosition(OsmAnd::Utilities::convertLatLonTo31(pinLocation(picture)))
            .setBaseOrder(-85000).setPinIcon(icon).buildAndAddToCollection(m_pins);
    }
    renderer.addSymbolsProvider(m_pins, true);
}

QList<QString> StreetImageryRenderer::picturesAt(OsmAnd::IMapRenderer &renderer,
                                                         const OsmAnd::PointI &point, qreal scale) const
{
    QList<QString> result;
    if (m_pins)
        for (const auto &picture : pinsAt(renderer, scale, point, m_features.pictures, true))
            result.append(picture.id);
    return result;
}
