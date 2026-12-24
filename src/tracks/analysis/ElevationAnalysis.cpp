#include <OsmAndCore/QtExtensions.h>
#include <OsmAndCore/Utilities.h>

#include "ElevationAnalysis.h"

double ElevationAnalysis::distance(const QPointF &a, const QPointF &b)
{
    return OsmAnd::Utilities::distance(a.x(), a.y(), b.x(), b.y());
}
