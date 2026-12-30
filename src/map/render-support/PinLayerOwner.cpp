#include "PinLayerOwner.h"

#include "map/marker-artwork/MarkerArtwork.h"
#include "map/render-support/MapRenderPrimitives.h"
#include <OsmAndCore/IFavoriteLocation.h>
#include <map>
#include <tuple>
#include <utility>

using namespace MarkerArtwork;
using namespace MapRenderPrimitives;

void PinLayerOwner::synchronize(
    const std::shared_ptr<const OsmAnd::IFavoriteLocationsCollection> &favorites,
    MapMarkers *markerOwner, const QList<MapMarkers::Marker> &markers, quint64 notesRevision,
    const std::function<QList<OsmNotes::Pin>()> &notes, quint64 mediaRevision,
    const std::function<QList<MediaNotes::Pin>()> &media)
{
    m_markerOwner = markerOwner;
    if (m_favoriteLocations != favorites) {
        m_favoriteLocations = favorites;
        m_favoritesPending = true;
    }
    if (m_mapMarkerItems != markers) {
        m_mapMarkerItems = markers;
        m_mapMarkersPending = true;
    }
    if (m_notesRevision != notesRevision) {
        m_notesRevision = notesRevision;
        m_noteItems = notes();
        m_notesPending = true;
    }
    if (m_mediaNotesRevision != mediaRevision) {
        m_mediaNotesRevision = mediaRevision;
        m_mediaItems = media();
        m_mediaPending = true;
    }
}

void PinLayerOwner::updateFavorites(OsmAnd::IMapRenderer &renderer, qreal scale)
{
    if (!std::exchange(m_favoritesPending, false))
        return;
    removeSymbolsProvider(renderer, m_favoritePins);
    if (!m_favoriteLocations || m_favoriteLocations->getFavoriteLocationsCount() == 0)
        return;

    m_favoritePins = std::make_shared<OsmAnd::MapMarkersCollection>();
    std::map<std::tuple<quint32, QString, QString>, sk_sp<const SkImage>> icons;
    int id = 0;
    for (const auto &favorite : m_favoriteLocations->getFavoriteLocations()) {
        if (favorite->isHidden())
            continue;
        const auto color = favorite->getColor().argb;
        const auto shape = favorite->getBackground();
        const auto icon = favorite->getIcon();
        auto [cached, inserted] = icons.try_emplace({color, shape, icon});
        if (inserted)
            cached->second = favoritePin(scale, QColor::fromRgba(color), shape, icon);
        const auto &image = cached->second;
        if (image)
            addCenteredPin(m_favoritePins, id++, favorite->getPosition31(), 0, OsmAnd::SingleSkImage(image));
    }
    renderer.addSymbolsProvider(m_favoritePins);
}

void PinLayerOwner::updateMarkers(OsmAnd::IMapRenderer &renderer, qreal scale)
{
    if (!std::exchange(m_mapMarkersPending, false))
        return;
    removeSymbolsProvider(renderer, m_mapMarkers);
    if (m_mapMarkerItems.isEmpty())
        return;

    m_mapMarkers = std::make_shared<OsmAnd::MapMarkersCollection>();
    QHash<int, sk_sp<const SkImage>> icons;
    int markerId = 0;
    for (const auto &marker : std::as_const(m_mapMarkerItems)) {
        auto icon = icons.constFind(marker.color);
        if (icon == icons.cend())
            icon = icons.insert(marker.color, placePin(scale, MapMarkers::color(marker.color)).sp);
        const auto symbol = addBottomPin(m_mapMarkers, markerId, marker.location,
                                         -190000 + markerId, OsmAnd::SingleSkImage(*icon), scale);
        ++markerId;
        symbol->setUpdateAfterCreated(true);
    }
    renderer.addSymbolsProvider(m_mapMarkers, true);
}

void PinLayerOwner::updateNotes(OsmAnd::IMapRenderer &renderer, qreal scale)
{
    if (!std::exchange(m_notesPending, false))
        return;
    removeSymbolsProvider(renderer, m_notePins);
    if (m_noteItems.isEmpty())
        return;

    m_notePins = std::make_shared<OsmAnd::MapMarkersCollection>();
    QHash<int, sk_sp<const SkImage>> icons;
    int markerId = 0;
    for (const auto &note : std::as_const(m_noteItems)) {
        const int type = note.draft ? 2 : note.closed ? 1 : 0;
        auto icon = icons.constFind(type);
        if (icon == icons.cend())
            icon = icons.insert(type, notePin(scale, note.closed, note.draft).sp);
        addCenteredPin(m_notePins, markerId++,
            OsmAnd::Utilities::convertLatLonTo31({note.location.y(), note.location.x()}),
            note.draft ? -192001 : -192000, OsmAnd::SingleSkImage(*icon), true);
    }
    renderer.addSymbolsProvider(m_notePins, true);
}

void PinLayerOwner::updateMedia(OsmAnd::IMapRenderer &renderer, qreal scale, bool visible)
{
    const bool visibilityChanged = visible != bool(m_mediaPins) && !m_mediaItems.isEmpty();
    if (!std::exchange(m_mediaPending, false) && !visibilityChanged)
        return;
    removeSymbolsProvider(renderer, m_mediaPins);
    if (!visible || m_mediaItems.isEmpty())
        return;

    m_mediaPins = std::make_shared<OsmAnd::MapMarkersCollection>();
    const auto icon = placePin(scale, QColor(QStringLiteral("#6643a5")));
    for (int id = 0; id < m_mediaItems.size(); ++id) {
        OsmAnd::MapMarkerBuilder builder;
        anchorPlacePin(builder, scale);
        builder.setMarkerId(id).setPosition(OsmAnd::Utilities::convertLatLonTo31(pinLocation(m_mediaItems.at(id))))
            .setBaseOrder(-191000).setUpdateAfterCreated(true).setPinIcon(icon).buildAndAddToCollection(m_mediaPins);
    }
    renderer.addSymbolsProvider(m_mediaPins, true);
}
