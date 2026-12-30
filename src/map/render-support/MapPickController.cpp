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
#include <OsmAndCore/IFavoriteLocation.h>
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
    using Action = std::function<void(MapView *)>;
    QVariantList candidates;
    QList<Action> actions;
    auto add = [&](QVariantMap candidate, Action action) {
        candidate.insert(QStringLiteral("actionIndex"), actions.size());
        candidates.append(candidate);
        actions.append(std::move(action));
    };
    for (const auto &target : ais.targetsAt(renderer, point, scale)) {
        auto name = target.details.value(QStringLiteral("name")).toString();
        if (name.isEmpty())
            name = target.details.value(QStringLiteral("mmsi")).toString();
        add({{QStringLiteral("name"), name},
             {QStringLiteral("category"), QCoreApplication::translate("MapPickController", "AIS target")}},
            [target, revision = ais.revision()](MapView *view) {
                if (view->m_aisRevision == revision)
                    emit view->aisTargetSelected(target.location, target.details);
            });
    }
    for (const auto &osmNote : MapRenderPrimitives::pinsAt(renderer, scale, point, pins.notes()))
        add({{QStringLiteral("name"), osmNote.id},
             {QStringLiteral("category"), QCoreApplication::translate("MapPickController", "OSM note")}},
            [id = osmNote.id](MapView *view) { emit view->osmNoteSelected(id); });
    if (qRound(renderer.getZoom()) >= MediaNotes::MinimumZoom)
      for (const auto &mediaNote : MapRenderPrimitives::pinsAt(renderer, scale, point, pins.media(), true))
        add({{QStringLiteral("name"), mediaNote.id},
             {QStringLiteral("category"), QCoreApplication::translate("MapPickController", "Media note")}},
            [id = mediaNote.id](MapView *view) { emit view->mediaNoteSelected(id); });
    for (const auto &pin : tracks.waypointsAt(renderer, point, scale)) {
        add({{QStringLiteral("name"), pin.waypoint.value(QStringLiteral("name"))},
             {QStringLiteral("category"), QCoreApplication::translate("MapPickController", "Track waypoint")}},
            [pin, revision = tracks.waypointRevision()](MapView *view) {
                if (view->m_trackWaypointsRevision == revision)
                    emit view->trackWaypointSelected(pin.fileName, pin.waypoint);
            });
    }
    for (const auto &picture : panoramax.picturesAt(renderer, point, scale))
        add({{QStringLiteral("name"), picture}, {QStringLiteral("category"), QStringLiteral("Panoramax")}},
            [id = picture](MapView *view) { emit view->panoramaxPictureSelected(id); });
    for (const auto &picture : mapillary.picturesAt(renderer, point, scale))
        add({{QStringLiteral("name"), picture}, {QStringLiteral("category"), QStringLiteral("Mapillary")}},
            [id = picture](MapView *view) { emit view->mapillaryPictureSelected(id); });

    const auto winner = poi.nearest(renderer, point, scale);
    const auto favorites = pins.favorites();
    QHash<QString, MapMarkers::Marker> mergedMarkers;
    const int zoom = qRound(renderer.getZoom());
    if (zoom >= 3) {
        const qreal radius = (zoom <= 15 ? 10 : zoom <= 16 ? 14 : zoom <= 17 ? 16 : 18) * 1.5 * scale;
        for (const auto &marker : pins.markers()) {
            if (marker.fromFavorite || !marker.trackFile.isEmpty())
                continue;
            const auto position = OsmAnd::Utilities::convertLatLonTo31({marker.location.y(), marker.location.x()});
            OsmAnd::PointI pixel;
            if (!renderer.obtainScreenPointFromPosition(position, pixel, true)
                || pixel.x < point.x - radius || pixel.x > point.x + radius
                || pixel.y < point.y - radius / 2 || pixel.y > point.y + radius * 4)
                continue;
            bool duplicate = false;
            const auto sameLocation = [&marker](const QPointF &location) {
                return std::abs(marker.location.x() - location.x()) < 0.00001
                    && std::abs(marker.location.y() - location.y()) < 0.00001;
            };
            if (favorites) {
                for (const auto &favorite : favorites->getFavoriteLocations()) {
                    const auto location = favorite->getLatLon();
                    if (!favorite->isHidden() && sameLocation({location.longitude, location.latitude})) {
                        duplicate = true;
                        break;
                    }
                }
            }
            if (!duplicate && zoom >= TrackRenderer::WaypointMinimumZoom) {
                for (const auto &waypoint : tracks.visibleWaypoints()) {
                    if (sameLocation(waypoint.location)) {
                        duplicate = true;
                        break;
                    }
                }
            }
            if (duplicate)
                continue;
            if (!marker.poiOrigin.isEmpty()) {
                for (const auto &amenity : winner.amenities) {
                    const auto origin = PoiInterpretation::originId(*amenity);
                    const auto count = std::count_if(pins.markers().cbegin(), pins.markers().cend(),
                        [&origin](const auto &candidate) { return candidate.poiOrigin == origin; });
                    if (origin == marker.poiOrigin && count == 1) {
                        duplicate = true;
                        mergedMarkers.insert(origin, marker);
                        break;
                    }
                }
            }
            if (duplicate)
                continue;
            add({{QStringLiteral("name"), marker.name},
                 {QStringLiteral("category"), QCoreApplication::translate("MapPickController", "Map marker")}},
                [marker, owner = pins.markerOwner()](MapView *view) {
                    if (!owner || view->m_markers != owner || !owner->activeMarkers().contains(marker))
                        return;
                    view->showSelectionPin(marker.location);
                    emit view->mapMarkerSelected(marker.location, marker.name, marker.id);
                });
        }
    }
    QList<std::shared_ptr<OsmAnd::IFavoriteLocation>> favoriteChoices;
    QVariantList favoriteDetails;
    if (favorites) {
        for (const auto &favorite : favorites->getFavoriteLocations()) {
            if (favorite->isHidden())
                continue;
            OsmAnd::PointI pixel;
            if (!renderer.obtainScreenPointFromPosition(favorite->getPosition31(), pixel, true))
                continue;
            const auto delta = pixel - point;
            if (double(delta.x) * delta.x + double(delta.y) * delta.y >= std::pow(18 * scale, 2))
                continue;
            const auto location = favorite->getLatLon();
            const QVariantMap details{
                {QStringLiteral("location"), QPointF(location.longitude, location.latitude)},
                {QStringLiteral("name"), favorite->getTitle()},
                {QStringLiteral("description"), favorite->getDescription()},
                {QStringLiteral("address"), favorite->getAddress()},
                {QStringLiteral("group"), favorite->getGroup()},
                {QStringLiteral("favorite"), true},
                {QStringLiteral("favoriteIndex"), favoriteChoices.size()}
            };
            favoriteChoices.append(favorite);
            favoriteDetails.append(details);
            add(details, [favorites, favorite, details](MapView *view) {
                if (!view->favoriteChoiceValid(favorites, favorite, details))
                    return;
                view->showSelectionPin(details.value(QStringLiteral("location")).toPointF());
                emit view->favoriteSelected(details.value(QStringLiteral("location")).toPointF(),
                                            details.value(QStringLiteral("name")).toString(),
                                            details.value(QStringLiteral("description")).toString(),
                                            details.value(QStringLiteral("address")).toString());
            });
        }
    }
    for (const auto &stop : winner.stops) {
        const auto location = stop->location;
        const auto name = stop->getName(QLocale().name().section(QLatin1Char('_'), 0, 0), false);
        const auto id = QString::number(stop->id.id);
        add({{QStringLiteral("name"), name},
             {QStringLiteral("category"), QCoreApplication::translate("MapPickController", "Transit stop")}},
            [location, name, id](MapView *view) {
                emit view->transitStopSelected({location.longitude, location.latitude}, name, id);
            });
    }
    auto details = [](const std::shared_ptr<const OsmAnd::Amenity> &amenity) {
        const auto location = OsmAnd::Utilities::convert31ToLatLon(amenity->position31);
        auto name = amenity->getName(QLocale().name().section(QLatin1Char('_'), 0, 0), false);
        const auto categories = amenity->getDecodedCategories();
        auto category = categories.isEmpty() ? QString() : categories.first().subcategory;
        const bool wikipedia = std::any_of(categories.cbegin(), categories.cend(), [](const auto &value) {
            return value.category == QLatin1String("osmwiki");
        }) || !amenity->getDecodedValue(QStringLiteral("wikipedia")).isEmpty();
        category.replace(QLatin1Char('_'), QLatin1Char(' '));
        if (name.isEmpty() && !category.isEmpty()) {
            name = category;
            name[0] = name.at(0).toUpper();
            category.clear();
        }
        return QVariantMap{{QStringLiteral("location"), QPointF(location.longitude, location.latitude)},
                           {QStringLiteral("name"), name}, {QStringLiteral("category"), category},
                           {QStringLiteral("wikipedia"), wikipedia},
                           {QStringLiteral("osmPoi"), PoiInterpretation::details(*amenity)}};
    };
    for (const auto &amenity : winner.amenities) {
        auto selectedPoi = details(amenity);
        const auto origin = PoiInterpretation::originId(*amenity);
        const auto marker = mergedMarkers.value(origin);
        if (!marker.id.isEmpty()) {
            auto osmPoi = selectedPoi.value(QStringLiteral("osmPoi")).toMap();
            osmPoi.insert(QStringLiteral("markerIdentity"), marker.id);
            selectedPoi.insert(QStringLiteral("osmPoi"), osmPoi);
        }
        add(selectedPoi, [selectedPoi, marker, owner = pins.markerOwner()](MapView *view) {
            if (!marker.id.isEmpty()
                && (!owner || view->m_markers != owner || !owner->activeMarkers().contains(marker)))
                return;
            view->showSelectionPin(selectedPoi.value(QStringLiteral("location")).toPointF());
            emit view->poiSelected(selectedPoi.value(QStringLiteral("location")).toPointF(),
                                   selectedPoi.value(QStringLiteral("name")).toString(),
                                   selectedPoi.value(QStringLiteral("category")).toString(),
                                   selectedPoi.value(QStringLiteral("wikipedia")).toBool(),
                                   selectedPoi.value(QStringLiteral("osmPoi")).toMap());
        });
    }
    if (actions.isEmpty())
        return;
    if (actions.size() == 1) {
        queueSelection(generation, actions.first());
        return;
    }
    queueSelection(generation, [candidates, actions, favorites, favoriteChoices, favoriteDetails](MapView *view) {
        view->clearFavoriteChoices();
        view->m_mapChoices = actions;
        view->m_choiceFavorites = favorites;
        view->m_favoriteChoices = favoriteChoices;
        view->m_favoriteChoiceDetails = favoriteDetails;
        emit view->multiplePoisSelected(candidates);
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
