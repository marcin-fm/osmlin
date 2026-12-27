#include "RouteCalculationRequest.h"

#include "RerouteLifecycle.h"
#include "routing/options/AvoidedRoads.h"
#include "routing/options/OnlineRoutingConfiguration.h"
#include "routing/options/RoutingOptionStore.h"
#include "routing/options/RoutingProfileTransaction.h"
#include "routing/progress/RouteProgressSession.h"
#include "routing/provider/TrackFollowingState.h"
#include "routing/recovery/NavigationRecovery.h"
#include "routing/stop-edit/RouteTargets.h"

#include <QtConcurrentRun>
#include <utility>

RouteProvider::Options RouteCalculationRequest::optionsForProfile(
    const RoutingOptionStore &options, const AvoidedRoads &avoidedRoads,
    QSettings *settings, const QString &profile)
{
    auto result = options.options(profile);
    result.avoidedRoads = avoidedRoads.roads(profile);
    return OnlineRoutingConfiguration(settings, profile).apply(result);
}

QFuture<RouteProvider::Route> RouteCalculationRequest::start(const Sources &s, const QPointF &start)
{
    auto options = optionsForProfile(s.options, s.avoidedRoads, s.settings, s.profile.router());
    s.reroute.captureRequest(s.progress.passed());
    if (s.track.active()) {
        const auto request = s.track.calculationRequest(
            s.progress.latestFix(), s.reroute.active(), s.guidance.resuming());
        if (s.targets.destinationSet())
            return QtConcurrent::run(RouteProvider::followTrackWithTargets, request.selection, s.maps,
                                     s.profile.router(), request.approach, std::move(options), s.targets.end(),
                                     s.targets.allStops().sliced(s.reroute.requestedStops()));
        return QtConcurrent::run(RouteProvider::followTrack, request.selection, s.maps, s.profile.router(),
                                 request.approach, std::move(options));
    }
    const bool transit = s.profile.router() == RouteProvider::transitProfile;
    auto stops = transit ? QList<QPointF>() : s.targets.allStops().sliced(s.reroute.requestedStops());
    auto walkingOptions = transit ? optionsForProfile(s.options, s.avoidedRoads, s.settings,
                                                       QStringLiteral("pedestrian"))
                                  : RouteProvider::Options();
    return QtConcurrent::run(RouteProvider::calculate, s.maps, start, s.targets.end(), s.profile.router(),
                             std::move(stops), std::move(options), std::move(walkingOptions));
}
