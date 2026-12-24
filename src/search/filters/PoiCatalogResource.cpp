#include <OsmAndCore/QtExtensions.h>

#include "PoiCatalog.h"
#include "../places/PlaceSearch.h"

#include <OsmAndCore/ICoreResourcesProvider.h>
#include <OsmAndCore.h>

const PoiCatalog &sharedPoiCatalog()
{
    static const auto catalog = [] {
        const auto resources = OsmAnd::getCoreResourcesProvider();
        if (!resources)
            return PoiCatalog{};
        return parsePoiCatalog(resources->getResource(QStringLiteral("poi/poi_types.xml")),
                               PlaceSearch::poiTitle);
    }();
    return catalog;
}
