#pragma once

#include "routing/RouteProvider.h"
#include <OsmAndCore/GpxDocument.h>
#include <vector>

class TurnType;

namespace RouteProviderInternal {
QString instruction(TurnType &turn);
QList<RouteProvider::Lane> laneDirections(const std::vector<int> &encoded);
QList<QPointF> gpxPoints(const QList<OsmAnd::Ref<OsmAnd::GpxDocument::WptPt>> &source,
                         QList<qsizetype> *indices, const RouteProvider::WorkerProgress &progress);
void addSegmentTime(RouteProvider::Route &route, qsizetype first, qsizetype last,
                    double seconds, double fallbackSpeed);
RouteProvider::Route calculateRoadRoute(const QList<QUrl> &maps, const QPointF &start, const QPointF &end,
                                       const QString &profile, const QList<QPointF> &stops,
                                       const RouteProvider::Options &options,
                                       RouteProvider::RouteGeometry *geometry = nullptr,
                                       const std::shared_ptr<RouteProvider::ApproximationProgress> &progress = {});
RouteProvider::Route calculateStraightRoute(const QPointF &start, const QPointF &end,
                                           const QList<QPointF> &stops,
                                           double speed = RouteProvider::profileSpeed(RouteProvider::aircraftProfile));
}
