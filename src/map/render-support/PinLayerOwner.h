#pragma once

#include <OsmAndCore/QtExtensions.h>

#include "places/MapMarkers.h"
#include "editing/OsmNotes.h"
#include "media/MediaNotes.h"
#include <OsmAndCore/IFavoriteLocationsCollection.h>
#include <OsmAndCore/Map/IMapRenderer.h>
#include <OsmAndCore/Map/MapMarkersCollection.h>
#include <functional>

class PinLayerOwner
{
public:
    void synchronize(const std::shared_ptr<const OsmAnd::IFavoriteLocationsCollection> &favorites,
                     MapMarkers *markerOwner, const QList<MapMarkers::Marker> &markers,
                     quint64 notesRevision, const std::function<QList<OsmNotes::Pin>()> &notes,
                     quint64 mediaRevision, const std::function<QList<MediaNotes::Pin>()> &media);

    void updateFavorites(OsmAnd::IMapRenderer &renderer, qreal scale);
    void updateMarkers(OsmAnd::IMapRenderer &renderer, qreal scale);
    void updateNotes(OsmAnd::IMapRenderer &renderer, qreal scale);
    void updateMedia(OsmAnd::IMapRenderer &renderer, qreal scale, bool visible);
    const QList<OsmNotes::Pin> &notes() const { return m_noteItems; }
    const QList<MediaNotes::Pin> &media() const { return m_mediaItems; }
    const QList<MapMarkers::Marker> &markers() const { return m_mapMarkerItems; }
    QPointer<MapMarkers> markerOwner() const { return m_markerOwner; }
    const std::shared_ptr<const OsmAnd::IFavoriteLocationsCollection> &favorites() const { return m_favoriteLocations; }

private:
    std::shared_ptr<const OsmAnd::IFavoriteLocationsCollection> m_favoriteLocations;
    std::shared_ptr<OsmAnd::MapMarkersCollection> m_favoritePins;
    bool m_favoritesPending = false;
    std::shared_ptr<OsmAnd::MapMarkersCollection> m_mapMarkers;
    QPointer<MapMarkers> m_markerOwner;
    QList<MapMarkers::Marker> m_mapMarkerItems;
    bool m_mapMarkersPending = false;
    std::shared_ptr<OsmAnd::MapMarkersCollection> m_notePins;
    QList<OsmNotes::Pin> m_noteItems;
    quint64 m_notesRevision = 0;
    bool m_notesPending = false;
    std::shared_ptr<OsmAnd::MapMarkersCollection> m_mediaPins;
    QList<MediaNotes::Pin> m_mediaItems;
    quint64 m_mediaNotesRevision = 0;
    bool m_mediaPending = false;
};
