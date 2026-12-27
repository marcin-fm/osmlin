#pragma once

#include "routing/RouteProvider.h"

#include <QFuture>

class AvoidedRoads;
class QSettings;
class RerouteLifecycle;
class RouteProgressSession;
class RouteTargets;
class RoutingOptionStore;
class RoutingProfileTransaction;
class TrackFollowingState;
namespace NavigationRecovery { class GuidanceCalculation; }

// Reads live state only when the scheduler admits the calculation.
class RouteCalculationRequest
{
public:
    struct Sources {
        const QList<QUrl> &maps;
        const RouteTargets &targets;
        const RoutingProfileTransaction &profile;
        const RoutingOptionStore &options;
        const AvoidedRoads &avoidedRoads;
        QSettings *settings;
        const TrackFollowingState &track;
        const RouteProgressSession &progress;
        RerouteLifecycle &reroute;
        const NavigationRecovery::GuidanceCalculation &guidance;
    };

    static RouteProvider::Options optionsForProfile(const RoutingOptionStore &options,
                                                     const AvoidedRoads &avoidedRoads,
                                                     QSettings *settings, const QString &profile);
    static QFuture<RouteProvider::Route> start(const Sources &sources, const QPointF &start);
};
