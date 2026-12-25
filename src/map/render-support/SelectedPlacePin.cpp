#include "SelectedPlacePin.h"

#include "map/marker-artwork/MarkerArtwork.h"

#include <OsmAndCore/Map/MapMarkerBuilder.h>
#include <OsmAndCore/Map/MapSymbol.h>

void SelectedPlacePin::show(OsmAnd::IMapRenderer &renderer, const OsmAnd::PointI &location,
                            const QString &caption, qreal scale)
{
    if (!m_provider) {
        OsmAnd::TextRasterizer::Style captionStyle;
        captionStyle.setSize(14 * scale).setBold(true)
            .setColor(OsmAnd::ColorARGB(0xff202020u))
            .setHaloColor(OsmAnd::ColorARGB(0xffffffffu))
            .setHaloRadius(qRound(2 * scale));
        m_provider = std::make_shared<OsmAnd::MapMarkersCollection>();
        m_marker = OsmAnd::MapMarkerBuilder()
            .setPosition(location)
            .setBaseOrder(-200001)
            .setPinIcon(MarkerArtwork::placePin(scale, QColor(QStringLiteral("#2166ca"))))
            .setPinIconVerticalAlignment(OsmAnd::MapMarker::Bottom)
            .setPinIconHorisontalAlignment(OsmAnd::MapMarker::CenterHorizontal)
            .setCaptionStyle(captionStyle)
            .setCaptionTopSpace(4 * scale)
            .buildAndAddToCollection(m_provider);
        renderer.addSymbolsProvider(m_provider, true);
    } else if (m_marker) {
        m_marker->setPosition(location);
        m_marker->setIsHidden(false);
    }

    if (m_marker)
        m_marker->setCaption(caption);
}

void SelectedPlacePin::hide(OsmAnd::IMapRenderer &renderer, bool refreshSubsections)
{
    if (!m_marker || m_marker->isHidden())
        return;

    m_marker->setIsHidden(true);
    if (refreshSubsections)
        renderer.refreshSubsections({renderer.getSymbolsProviderSubsection(m_provider)});
}

void SelectedPlacePin::reset(OsmAnd::IMapRenderer *renderer)
{
    if (renderer && m_provider)
        renderer->removeSymbolsProvider(m_provider);
    m_marker.reset();
    m_provider.reset();
}
