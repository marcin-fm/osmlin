#pragma once

#include <OsmAndCore/QtExtensions.h>
#include <OsmAndCore/Data/ObfPoiSectionReader.h>
#include "search/MapSearch.h"

namespace PoiOverlayFilter {
OsmAnd::ObfPoiSectionReader::VisitorFunction make(const QStringList &selected,
    const QStringList &languages, const QList<MapSearch::PoiQuery> &queries);
}
