#pragma once

#include "routing/RouteProgress.h"
#include "settings/UnitFormatter.h"

#include <QGeoPositionInfo>
#include <QVariantMap>
#include <functional>

namespace NavigationPresentation
{
struct Preferences {
    std::function<UnitFormatter::SpeedUnit()> speedUnit;
    std::function<UnitFormatter::DistanceUnit()> distanceUnit;
    std::function<double()> speedLimitTolerance;
    std::function<bool()> alwaysShowSpeedLimit;
    std::function<bool()> fastProfile;
};

QVariantMap build(const RouteProvider::Route &route, const RouteProgress::Update &progress,
                  const QGeoPositionInfo &fix, bool guiding, bool rerouting,
                  bool trackUsesLinkedRoad, const Preferences &preferences);
QString guidanceText(const RouteProgress::Update &progress, bool rerouting, bool aircraftProfile,
                     UnitFormatter::DistanceUnit distanceUnit);
}
