#include "RerouteLifecycle.h"
#include "RerouteDirectionPolicy.h"
#include "RouteCalculationScheduler.h"

#include <algorithm>

bool RerouteLifecycle::begin(bool estimated, bool offRoute, bool offRouteEnabled,
                             bool wrongDirection, bool wrongDirectionEnabled, bool aircraft,
                             const RouteCalculationScheduler &scheduler)
{
    if (estimated || m_active || scheduler.busy()
        || !((offRoute && offRouteEnabled) || (wrongDirection && wrongDirectionEnabled && !aircraft))
        || (m_finished.isValid() && !m_finished.hasExpired(m_wait)))
        return false;
    m_active = true;
    return true;
}

void RerouteLifecycle::cancel(RouteCalculationScheduler &scheduler)
{
    if (!m_active)
        return;
    m_active = false;
    scheduler.discardCurrent();
}

void RerouteLifecycle::resetRetry()
{
    m_wait = 0;
    m_finished.invalidate();
}

void RerouteLifecycle::captureRequest(qsizetype passedStops)
{
    m_requestedStops = m_active ? passedStops : 0;
}

RerouteLifecycle::Completion RerouteLifecycle::complete(qsizetype passedStops, quint64 generation)
{
    m_active = false;
    Completion completion{Completion::Obsolete, m_requestedStops, generation, false};
    if (m_requestedStops != passedStops) {
        resetRetry();
        return completion;
    }
    m_wait = std::clamp(m_wait * 3 / 2, 3000, 120000);
    m_finished.start();
    completion.outcome = Completion::Pending;
    return completion;
}

bool RerouteLifecycle::needsEmptyRouteError(const RouteProvider::Route &route) const
{
    return route.error.isEmpty() && route.points.size() < 2;
}

void RerouteLifecycle::decide(Completion &completion, const RouteProvider::Route &route,
                              const QGeoPositionInfo &fix, qsizetype passedStops)
{
    if (!route.error.isEmpty() || m_requestedStops != passedStops) {
        completion.outcome = Completion::Retain;
    } else {
        completion.outcome = Completion::Install;
        completion.againstMovement = RerouteDirectionPolicy::isAgainstMovement(route, fix);
        if (completion.againstMovement)
            m_wait = 3000;
    }
}

bool RerouteLifecycle::mayReport(const Completion &completion, qsizetype passedStops,
                                 quint64 generation) const
{
    return completion.outcome != Completion::Obsolete && completion.calculationGeneration == generation
        && m_requestedStops == completion.requestedStops && passedStops == completion.requestedStops;
}
