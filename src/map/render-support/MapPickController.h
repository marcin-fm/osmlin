#pragma once

#include <OsmAndCore/QtExtensions.h>
#include "SelectedPlacePin.h"
#include <QPointer>
#include <memory>

class MapView;
class AisRenderer;
class PinLayerOwner;
class TrackRenderer;
class StreetImageryRenderer;
class MapPoiOverlayRenderer;

// Render-thread owner; the guarded view is accessed only by queued GUI completions.
class MapPickController
{
public:
    enum class PointKind { Route, Measurement, Map };
    explicit MapPickController(MapView *view);
    void pickSymbol(OsmAnd::IMapRenderer &renderer, const OsmAnd::PointI &point, qreal scale,
                    uint generation, AisRenderer &ais, PinLayerOwner &pins, TrackRenderer &tracks,
                    StreetImageryRenderer &panoramax, StreetImageryRenderer &mapillary,
                    MapPoiOverlayRenderer &poi);
    void pickPoint(OsmAnd::IMapRenderer &renderer, const OsmAnd::PointI &point, qreal scale,
                   uint generation, PointKind kind);
    void show(OsmAnd::IMapRenderer &renderer, const OsmAnd::PointI &location, const QString &caption, qreal scale);
    void hide(OsmAnd::IMapRenderer &renderer, bool refreshSubsections);
    void reset(OsmAnd::IMapRenderer *renderer);

private:
    template<typename Selection> void queueSelection(uint generation, Selection select);
    const std::shared_ptr<QPointer<MapView>> m_view;
    SelectedPlacePin m_pin;
};
