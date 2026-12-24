#pragma once

#include "routing/RouteProximity.h"
#include "search/MapSearch.h"

namespace RoutePoiSearch {
QList<RouteProximity::Match> find(const MapSearch::PoiQuery &query, const QList<QPointF> &route,
    int radius, const std::shared_ptr<OsmAnd::SimpleQueryController> &controller);
}
