#pragma once

#include "search/MapSearch.h"
#include "search/filters/PoiFilterRules.h"

namespace OsmAnd {
class Amenity;
class IObfsCollection;
class SimpleQueryController;
}

namespace PlaceSearch {
QString poiTitle(QString key);
bool matchesPoi(const OsmAnd::Amenity &poi, bool checkName, const QString &name,
                const PoiConditions &conditions, const QDateTime &now);
QList<MapSearch::Result> find(
    const std::shared_ptr<const OsmAnd::IObfsCollection> &collection,
    const QString &query, const QPointF &center, const QString &language,
    const PoiCategories &categoryFilter, const QString &savedName,
    const PoiConditions &conditions, int searchRadius,
    MapSearch::AddressMode addressMode, const MapSearch::AddressSources &addressSources,
    const std::optional<MapSearch::LastCity> &lastCity, bool endsWithWordSeparator,
    const std::shared_ptr<OsmAnd::SimpleQueryController> &controller);
}
