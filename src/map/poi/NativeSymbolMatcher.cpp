#include "NativeSymbolMatcher.h"

#include <OsmAndCore/Data/Amenity.h>
#include <OsmAndCore/Data/TransportStop.h>
#include <OsmAndCore/Map/AmenitySymbolsProvider.h>
#include <OsmAndCore/Map/IMapRenderer.h>
#include <OsmAndCore/Map/MapSymbol.h>
#include <OsmAndCore/Map/TransportStopSymbolsProvider.h>
#include <OsmAndCore/Utilities.h>
#include <QtMath>
#include <algorithm>
#include <limits>

namespace NativeSymbolMatcher {

Winner nearest(OsmAnd::IMapRenderer &renderer, const OsmAnd::PointI &point, qreal scale,
               bool stopOverlay, const QStringList &categories, const QList<PoiQuery> &queries)
{
    // POIMapLayer uses a touch radius that increases with zoom.
    const auto zoom = renderer.getZoom();
    const int radius = qRound((zoom <= 15 ? 10 : zoom <= 16 ? 14 : zoom <= 17 ? 16 : 18) * scale);
    const OsmAnd::AreaI area(point.y - radius, point.x - radius, point.y + radius, point.x + radius);
    Winner winner;
    QList<std::pair<double, std::shared_ptr<const OsmAnd::Amenity>>> candidates;
    auto nearestDistance = double(radius) * radius;
    for (const auto &hit : renderer.getSymbolsIn(area)) {
        const auto symbols = hit.mapSymbol->group.lock();
        const auto stop = std::dynamic_pointer_cast<const OsmAnd::TransportStopSymbolsProvider::TransportStopSymbolsGroup>(symbols);
        if (stop && stopOverlay) {
            if (stop->transportStop->isMissingStop() || stop->transportStop->isDeleted())
                continue;
            OsmAnd::PointI pixel;
            if (!renderer.obtainScreenPointFromPosition(
                    OsmAnd::Utilities::convertLatLonTo31(stop->transportStop->location), pixel))
                continue;
            const auto delta = pixel - point;
            const double distance = double(delta.x) * delta.x + double(delta.y) * delta.y;
            if (distance <= double(radius) * radius
                && std::none_of(winner.stops.cbegin(), winner.stops.cend(), [&stop](const auto &candidate) {
                    return candidate->id.id == stop->transportStop->id.id;
                }))
                winner.stops.append(stop->transportStop);
            if (distance <= nearestDistance) {
                nearestDistance = distance;
                winner.stop = stop->transportStop;
                winner.amenity.reset();
            }
            continue;
        }
        const auto group = std::dynamic_pointer_cast<const OsmAnd::AmenitySymbolsProvider::AmenitySymbolsGroup>(symbols);
        if (!group)
            continue;
        const auto &poi = group->amenity;
        const auto poiCategories = poi->getDecodedCategories();
        if (std::none_of(poiCategories.cbegin(), poiCategories.cend(), [&categories](const auto &category) {
                return categories.contains(category.category);
            }) && std::none_of(queries.cbegin(), queries.cend(),
                [&poi](const auto &query) { return query.matches(*poi); }))
            continue;

        OsmAnd::PointI pixel;
        if (!renderer.obtainScreenPointFromPosition(poi->position31, pixel))
            continue;
        const auto delta = pixel - point;
        const double distance = double(delta.x) * delta.x + double(delta.y) * delta.y;
        if (distance <= double(radius) * radius) {
            const auto duplicate = std::any_of(candidates.cbegin(), candidates.cend(), [&poi](const auto &candidate) {
                return candidate.second == poi
                    || (poi->id.id != 0 && poi->id.id != std::numeric_limits<uint64_t>::max()
                        && candidate.second->id.id == poi->id.id);
            });
            if (!duplicate)
                candidates.append({distance, poi});
        }
        if (distance < nearestDistance || (!winner.stop && distance == nearestDistance)) {
            nearestDistance = distance;
            winner.amenity = poi;
            winner.stop.reset();
        }
    }
    std::stable_sort(candidates.begin(), candidates.end(),
                     [](const auto &a, const auto &b) { return a.first < b.first; });
    for (const auto &candidate : candidates)
        winner.amenities.append(candidate.second);
    return winner;
}

}
