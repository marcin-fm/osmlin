#include "RouteCalculationRequest.h"

#include "CalculationLifecycle.h"
#include "routing/options/AvoidedRoads.h"
#include "routing/options/OnlineRoutingConfiguration.h"
#include "routing/options/RoutingOptionStore.h"
#include "routing/options/RoutingProfileTransaction.h"
#include "routing/progress/RouteProgressSession.h"
#include "routing/provider/TrackFollowingState.h"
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

static QFuture<RouteProvider::Route> startRequest(const RouteCalculationSources &s, const QPointF &start,
                                                 RerouteLifecycle &reroute, bool resumingGuidance,
                                                 const RouteProvider::WorkerProgress &progress)
{
    using RouteCalculationRequest::optionsForProfile;
    auto options = optionsForProfile(s.options, s.avoidedRoads, s.settings, s.profile.router());
    options.progress = progress;
    reroute.captureRequest(s.progress.passed());
    if (s.track.active()) {
        const auto request = s.track.calculationRequest(
            s.progress.latestFix(), reroute.active(), resumingGuidance);
        if (s.targets.destinationSet())
            return QtConcurrent::run(RouteProvider::followTrackWithTargets, request.selection, s.maps,
                                     s.profile.router(), request.approach, std::move(options), s.targets.end(),
                                     s.targets.allStops().sliced(reroute.requestedStops()));
        return QtConcurrent::run(RouteProvider::followTrack, request.selection, s.maps, s.profile.router(),
                                 request.approach, std::move(options));
    }
    const bool transit = s.profile.router() == RouteProvider::transitProfile;
    auto stops = transit ? QList<QPointF>() : s.targets.allStops().sliced(reroute.requestedStops());
    auto walkingOptions = transit ? optionsForProfile(s.options, s.avoidedRoads, s.settings,
                                                       QStringLiteral("pedestrian"))
                                  : RouteProvider::Options();
    walkingOptions.progress = progress;
    return QtConcurrent::run(RouteProvider::calculate, s.maps, start, s.targets.end(), s.profile.router(),
                             std::move(stops), std::move(options), std::move(walkingOptions));
}

void CalculationLifecycle::scheduleRequest(const RouteCalculationSources &sources,
                                           std::optional<QPointF> rerouteStart)
{
    // The scheduler invokes this factory synchronously or drops it. A busy
    // planner retries admission with fresh sources when the worker finishes.
    using Request = RouteCalculationScheduler::Request;
    scheduler.schedule(rerouteStart ? Request::Reroute : Request::Replan, [&] {
        const QPointF start = rerouteStart ? *rerouteStart : sources.targets.start();
        return startRequest(sources, start, reroute, guidance.resuming(), scheduler.progress());
    });
}
