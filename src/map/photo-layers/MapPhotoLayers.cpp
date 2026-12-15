#include "map/MapView.h"

#include "imagery/StreetImageryLayer.h"
#include "media/MediaNotes.h"

MediaNotes *MapView::mediaNotes() const
{
    return m_mediaNotes;
}

void MapView::setMediaNotes(MediaNotes *notes)
{
    if (m_mediaNotes == notes)
        return;
    if (m_mediaNotes)
        disconnect(m_mediaNotes, nullptr, this, nullptr);
    m_mediaNotes = notes;
    const auto refresh = [this] {
        ++m_mediaNotesRevision;
        update();
    };
    if (notes) {
        connect(notes, &MediaNotes::notesChanged, this, refresh);
        connect(notes, &MediaNotes::showOnMapChanged, this, refresh);
        connect(notes, &QObject::destroyed, this, [this, refresh] {
            refresh();
            emit mediaNotesChanged();
        });
    }
    refresh();
    emit mediaNotesChanged();
}

StreetImageryLayer *MapView::panoramax() const
{
    return m_panoramax.layer;
}

StreetImageryLayer *MapView::mapillary() const
{
    return m_mapillary.layer;
}

void MapView::setPanoramax(StreetImageryLayer *layer)
{
    setImageryLayer(m_panoramax, layer, &MapView::panoramaxChanged);
}

void MapView::setMapillary(StreetImageryLayer *layer)
{
    setImageryLayer(m_mapillary, layer, &MapView::mapillaryChanged);
}

void MapView::setImageryLayer(MapViewPrivate::ImageryInput &input, StreetImageryLayer *layer,
                              void (MapView::*changed)())
{
    if (input.layer == layer)
        return;
    if (input.layer) {
        disconnect(input.layer, nullptr, this, nullptr);
        input.layer->setViewport({}, 0);
    }
    input.layer = layer;
    const auto refresh = [this, &input] {
        ++input.revision;
        update();
    };
    if (layer) {
        connect(layer, &StreetImageryLayer::featuresChanged, this, refresh);
        connect(layer, &StreetImageryLayer::enabledChanged, this, [this] { update(); });
        connect(layer, &StreetImageryLayer::showOnMapChanged, this, [this] { update(); });
        connect(layer, &QObject::destroyed, this, [this, refresh, changed] {
            refresh();
            emit (this->*changed)();
        });
    }
    refresh();
    emit (this->*changed)();
}
