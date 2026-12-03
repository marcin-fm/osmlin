#pragma once

#include <QGeoPositionInfo>
#include <QList>
#include <QPointF>

namespace TrackStartPointFinder {

// Points use the route provider's longitude/latitude order. A nonnegative distance
// to finish restricts recalculation to the part of the track around prior progress.
qsizetype find(const QList<QPointF> &track, const QGeoPositionInfo &position,
              double previousDistanceToFinish = -1, bool routePoints = false);

}
