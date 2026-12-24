#pragma once

#include "../RouteProvider.h"

#include <QGeoPositionInfo>

#include <optional>

namespace RouteDisplayPositionPolicy {

std::optional<QGeoPositionInfo> snappedPosition(const QGeoPositionInfo &fix,
                                                const RouteProvider::Route &route,
                                                qsizetype matchedEdge, bool fastProfile);

}
