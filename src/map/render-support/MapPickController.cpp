#include <OsmAndCore/QtExtensions.h>
#include "MapPickController.h"
#include "map/MapView.h"
#include "map/open/MapOpenRequests.h"
#include "PinLayerOwner.h"
#include "MapRenderPrimitives.h"
#include "marine/AisRenderer.h"
#include "tracks/rendering/TrackRenderer.h"
#include "imagery/StreetImageryRenderer.h"
#include "map/poi/MapPoiOverlayRenderer.h"
#include "media/MediaNotes.h"
#include "search/poi-interpretation/PoiInterpretation.h"
#include <OsmAndCore/Data/Amenity.h>
#include <OsmAndCore/Data/TransportStop.h>
#include <OsmAndCore/Utilities.h>
#include <QCoreApplication>
#include <QLocale>
#include <algorithm>

MapPickController::MapPickController(MapView *view) : m_view(std::make_shared<QPointer<MapView>>(view)) {}

template<typename Selection>
void MapPickController::queueSelection(uint generation, Selection select)
{
    QMetaObject::invokeMethod(qApp, [view = m_view, generation, select] {
        if (auto *item = view->data(); item && item->m_openRequests->generation() == generation)
            select(item);
    }, Qt::QueuedConnection);
}

void MapPickController::pickSymbol(OsmAnd::IMapRenderer &renderer, const OsmAnd::PointI &point, qreal scale,
                                   uint generation, AisRenderer &ais, PinLayerOwner &pins,
                                   TrackRenderer &tracks, StreetImageryRenderer &panoramax,
                                   StreetImageryRenderer &mapillary, MapPoiOverlayRenderer &poi)
{
    if (const auto target = ais.targetAt(renderer, point, scale)) {
        queueSelection(generation, [target = *target, revision = ais.revision()](MapView *view) {
            if (view->m_aisRevision == revision)
                emit view->aisTargetSelected(target.location, target.details);
        });
        return;
    }
    const auto *osmNote = MapRenderPrimitives::nearestPin(renderer, scale, point, pins.notes());
    const auto *mediaNote = !osmNote && qRound(renderer.getZoom()) >= MediaNotes::MinimumZoom
        ? MapRenderPrimitives::nearestPin(renderer, scale, point, pins.media(), true) : nullptr;
    if (osmNote || mediaNote) {
        queueSelection(generation, [id = osmNote ? osmNote->id : mediaNote->id, media = mediaNote != nullptr](MapView *view) {
            if (media)
                emit view->mediaNoteSelected(id);
            else
                emit view->osmNoteSelected(id);
        });
        return;
    }
    if (const auto pin = tracks.waypointAt(renderer, point, scale)) {
        queueSelection(generation, [pin = *pin, revision = tracks.waypointRevision()](MapView *view) {
            if (view->m_trackWaypointsRevision == revision)
                emit view->trackWaypointSelected(pin.fileName, pin.waypoint);
        });
        return;
    }
    auto picture = panoramax.pictureAt(renderer, point, scale);
    auto selected = &MapView::panoramaxPictureSelected;
    if (!picture) {
        picture = mapillary.pictureAt(renderer, point, scale);
        selected = &MapView::mapillaryPictureSelected;
    }
    if (picture) {
        queueSelection(generation, [id = *picture, selected](MapView *view) {
            emit (view->*selected)(id);
        });
        return;
    }
    const auto winner = poi.nearest(renderer, point, scale);
    const auto &closest = winner.amenity;
    const auto &closestStop = winner.stop;
    if (closestStop) {
        const auto location = closestStop->location;
        const auto name = closestStop->getName(QLocale().name().section(QLatin1Char('_'), 0, 0), false);
        const auto id = QString::number(closestStop->id.id);
        queueSelection(generation, [location, name, id](MapView *view) {
            emit view->transitStopSelected({location.longitude, location.latitude}, name, id);
        });
        return;
    }
    if (!closest)
        return;

    const auto location = OsmAnd::Utilities::convert31ToLatLon(closest->position31);
    auto name = closest->getName(QLocale().name().section(QLatin1Char('_'), 0, 0), false);
    const auto categories = closest->getDecodedCategories();
    auto category = categories.first().subcategory;
    const bool wikipedia = std::any_of(categories.cbegin(), categories.cend(), [](const auto &value) {
        return value.category == QLatin1String("osmwiki");
    }) || !closest->getDecodedValue(QStringLiteral("wikipedia")).isEmpty();
    category.replace(QLatin1Char('_'), QLatin1Char(' '));
    if (name.isEmpty() && !category.isEmpty()) {
        name = category;
        name[0] = name.at(0).toUpper();
        category.clear();
    }
    m_pin.show(renderer, closest->position31, {}, scale);
    const auto osmPoi = PoiInterpretation::details(*closest);
    queueSelection(generation, [location, name, category, wikipedia, osmPoi](MapView *view) {
        emit view->poiSelected({location.longitude, location.latitude}, name, category, wikipedia, osmPoi);
    });
}

void MapPickController::pickPoint(OsmAnd::IMapRenderer &renderer, const OsmAnd::PointI &point,
                                  qreal scale, uint generation, PointKind kind)
{
    OsmAnd::PointI location;
    if (!renderer.getLocationFromScreenPoint(point, location))
        return;
    if (kind == PointKind::Map)
        m_pin.show(renderer, location, {}, scale);
    const auto coordinates = OsmAnd::Utilities::convert31ToLatLon(location);
    queueSelection(generation, [coordinates, kind](MapView *view) {
        const QPointF location(coordinates.longitude, coordinates.latitude);
        if (kind == PointKind::Route)
            view->m_routePlanner.choosePoint(location);
        else if (kind == PointKind::Measurement)
            emit view->measurementPointPicked(location);
        else
            emit view->mapPointSelected(location);
    });
}

void MapPickController::show(OsmAnd::IMapRenderer &renderer, const OsmAnd::PointI &location,
                             const QString &caption, qreal scale)
{
    m_pin.show(renderer, location, caption, scale);
}

void MapPickController::hide(OsmAnd::IMapRenderer &renderer, bool refreshSubsections)
{
    m_pin.hide(renderer, refreshSubsections);
}

void MapPickController::reset(OsmAnd::IMapRenderer *renderer)
{
    m_pin.reset(renderer);
}
