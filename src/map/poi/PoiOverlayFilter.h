#pragma once

#include <OsmAndCore/QtExtensions.h>
#include <OsmAndCore/Data/ObfPoiSectionReader.h>
#include "search/filters/PoiQuery.h"

namespace PoiOverlayFilter {
OsmAnd::ObfPoiSectionReader::VisitorFunction make(const QStringList &selected,
    const QStringList &languages, const QList<PoiQuery> &queries);
}
