#pragma once

#include "routing/RouteProvider.h"

class AvoidedRoads;
class QSettings;
class RouteProgressSession;
class RouteTargets;
class RoutingOptionStore;
class RoutingProfileTransaction;
class TrackFollowingState;

struct RouteCalculationSources {
    const QList<QUrl> &maps;
    const RouteTargets &targets;
    const RoutingProfileTransaction &profile;
    const RoutingOptionStore &options;
    const AvoidedRoads &avoidedRoads;
    QSettings *settings;
    const TrackFollowingState &track;
    const RouteProgressSession &progress;
};

namespace RouteCalculationRequest {
RouteProvider::Options optionsForProfile(const RoutingOptionStore &options,
                                         const AvoidedRoads &avoidedRoads,
                                         QSettings *settings, const QString &profile);
}
