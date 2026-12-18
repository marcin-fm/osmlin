#include "PoiOverlayFilter.h"
#include "articles/WikiArticle.h"
#include <OsmAndCore/Data/Amenity.h>

namespace PoiOverlayFilter {
OsmAnd::ObfPoiSectionReader::VisitorFunction make(const QStringList &selected,
    const QStringList &languages, const QList<MapSearch::PoiQuery> &queries)
{
    const auto wikipedia = QStringLiteral("osmwiki");
    return [selected, languages, queries, wikipedia](const auto &amenity) {
        for (const auto &category : amenity->getDecodedCategories()) {
            if (category.category != wikipedia && selected.contains(category.category))
                return true;
        }
        if (selected.contains(wikipedia) && WikiArticle::matchesOverlayLanguages(*amenity, languages))
            return true;
        for (const auto &query : queries) {
            if (query.matches(*amenity))
                return true;
        }
        return false;
    };
}
}
