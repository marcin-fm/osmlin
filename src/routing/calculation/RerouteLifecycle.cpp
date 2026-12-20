#include "RerouteLifecycle.h"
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
    const Completion completion{m_requestedStops != passedStops, m_requestedStops, generation};
    if (completion.obsolete) {
        resetRetry();
    } else {
        m_wait = std::clamp(m_wait * 3 / 2, 3000, 120000);
        m_finished.start();
    }
    return completion;
}

void RerouteLifecycle::againstMovement()
{
    m_wait = 3000;
}

bool RerouteLifecycle::mayReport(const Completion &completion, qsizetype passedStops,
                                 quint64 generation) const
{
    return !completion.obsolete && completion.calculationGeneration == generation
        && m_requestedStops == completion.requestedStops && passedStops == completion.requestedStops;
}
