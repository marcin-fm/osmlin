#pragma once

#include <OsmAndCore/QtExtensions.h>
#include <OsmAndCore/PointsAndAreas.h>

#include "search/filters/PoiQuery.h"

#include <memory>

namespace OsmAnd {
class Amenity;
class IMapRenderer;
class TransportStop;
}

namespace NativeSymbolMatcher {

struct Winner {
    std::shared_ptr<const OsmAnd::Amenity> amenity;
    std::shared_ptr<const OsmAnd::TransportStop> stop;
    QList<std::shared_ptr<const OsmAnd::Amenity>> amenities;
    QList<std::shared_ptr<const OsmAnd::TransportStop>> stops;
};

Winner nearest(OsmAnd::IMapRenderer &renderer, const OsmAnd::PointI &point, qreal scale,
               bool stopOverlay, const QStringList &categories, const QList<PoiQuery> &queries);

}
