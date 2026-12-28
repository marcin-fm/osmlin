#pragma once

#include "search/PoiConditions.h"

#include <memory>

namespace OsmAnd {
class Amenity;
class IObfsCollection;
}

// Immutable-by-convention query value shared with map and route consumers.
struct PoiQuery {
    std::shared_ptr<const OsmAnd::IObfsCollection> collection;
    QHash<QString, QStringList> categories;
    QString name;
    QString language;
    PoiConditions conditions;

    bool matches(const OsmAnd::Amenity &place) const;
};
