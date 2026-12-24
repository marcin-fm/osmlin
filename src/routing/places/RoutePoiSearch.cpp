#include <OsmAndCore/QtExtensions.h>

#include "RoutePoiSearch.h"
#include "routing/RoutePoiCorridor.h"
#include "search/places/PlaceSearch.h"

#include <OsmAndCore/Data/Amenity.h>
#include <OsmAndCore/Search/AmenitiesInAreaSearch.h>
#include <OsmAndCore/SimpleQueryController.h>
#include <OsmAndCore/Utilities.h>
#include <QDateTime>
#include <QSet>

QList<RouteProximity::Match> RoutePoiSearch::find(const MapSearch::PoiQuery &query, const QList<QPointF> &route,
    int radius, const std::shared_ptr<OsmAnd::SimpleQueryController> &controller)
{
    if (!query.collection || query.categories.isEmpty() || route.size() < 2)
        return {};

    const RoutePoiCorridor corridor(route, radius);
    const auto now = QDateTime::currentDateTime();
    QList<RouteProximity::Place> places;
    QSet<quint64> seen;
    OsmAnd::AmenitiesInAreaSearch::Criteria criteria;
    criteria.categoriesFilter = query.categories;
    criteria.tileFilter = [&corridor](const OsmAnd::TileId &tile, OsmAnd::ZoomLevel zoom) {
        return corridor.containsTile(tile.x, tile.y, zoom);
    };
    OsmAnd::AmenitiesInAreaSearch(query.collection).performSearch(criteria, [&](const auto &, const auto &entry) {
        const auto &poi = *static_cast<const OsmAnd::AmenitiesInAreaSearch::ResultEntry &>(entry).amenity;
        if (controller->isAborted()
            || !PlaceSearch::matchesPoi(poi, !query.name.isEmpty(), query.name, query.conditions, now))
            return;
        const auto types = poi.getDecodedCategories();
        const auto detail = types.isEmpty() ? MapSearch::tr("Point of interest") : PlaceSearch::poiTitle(types.first().subcategory);
        const auto title = poi.getName(query.language, false);
        const auto location = OsmAnd::Utilities::convert31ToLatLon(poi.position31);
        // Generated IDs may be file-local, so do not deduplicate them across maps.
        if (poi.id.isOsmId()) {
            if (seen.contains(poi.id.id))
                return;
            seen.insert(poi.id.id);
        }
        places.append({title.isEmpty() ? detail : title, detail, {location.longitude, location.latitude}});
    }, controller);
    return controller->isAborted() ? QList<RouteProximity::Match>{}
                                   : RouteProximity::find(route, places, radius);
}
