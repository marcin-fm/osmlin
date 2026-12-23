#pragma once

#include "../RouteProvider.h"

#include <QGeoPositionInfo>

namespace RerouteDirectionPolicy {

bool isAgainstMovement(const RouteProvider::Route &route, const QGeoPositionInfo &fix);

}
