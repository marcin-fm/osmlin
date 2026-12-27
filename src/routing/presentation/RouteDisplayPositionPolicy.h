#pragma once

#include "../RouteProvider.h"
#include "../RouteProgress.h"

#include <QGeoPositionInfo>

#include <optional>

namespace RouteDisplayPositionPolicy {

std::optional<QGeoPositionInfo> snappedPosition(const QGeoPositionInfo &fix,
                                                const RouteProvider::Route &route,
                                                qsizetype matchedEdge, bool fastProfile);

QGeoPositionInfo displayPosition(const QGeoPositionInfo &fix, const RouteProvider::Route &route,
                                 const RouteProgress::Update *progress, bool snapToRoad,
                                 bool rerouting, bool fastProfile, bool *snapped);

}
