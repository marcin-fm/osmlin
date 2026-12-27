#include "routing/RoutePlanner.h"

#include <QSettings>
#include <utility>

void RoutePlanner::acceptCalculationResult(const RouteProvider::Route &result)
{
    const auto rollbackArrival = [&](ArrivalRecalculation::Snapshot snapshot, const QString &error) {
        const bool stopsChangedDuringRecalculation = m_calculationLifecycle.restoreArrival(
            std::move(snapshot), error, m_result, m_planning.targets, m_trackFollowing);
        const auto generation = m_calculationLifecycle.arrival.publicationGeneration();
        const auto guidanceGeneration = m_calculationLifecycle.live().publication();
        const QPointer<RoutePlanner> alive(this);
        setState(Ready);
        if (!alive || !alive->m_calculationLifecycle.arrival.publicationCurrent(generation)
            || alive->m_calculationLifecycle.live().publication() != guidanceGeneration)
            return;
        emit routeChanged();
        if (!alive || !alive->m_calculationLifecycle.arrival.publicationCurrent(generation)
            || alive->m_calculationLifecycle.live().publication() != guidanceGeneration)
            return;
        if (stopsChangedDuringRecalculation)
            emit stopsChanged();
        if (!alive || !alive->m_calculationLifecycle.arrival.publicationCurrent(generation)
            || alive->m_calculationLifecycle.live().publication() != guidanceGeneration)
            return;
        setArrivalPending(true);
    };

    const auto installResult = [&] {
        m_result.installFull(result);
        m_progressSession.installFullRoute();
        const auto publication = ++m_resultPublication;
        const QPointer<RoutePlanner> alive(this);
        const auto current = [&] { return alive && alive->m_resultPublication == publication; };
        if (m_recovery.restoring() && !recoveryCurrent(m_recovery.attempt()))
            return;
        setState(m_result.m_route.error.isEmpty() ? Ready : Failed);
        if (!current())
            return;
        if (m_result.m_route.error.isEmpty())
            emit routeCalculationSucceeded();
        if (!current())
            return;
        emit routeChanged();
        if (!current())
            return;
        emit nextTargetChanged();
        if (!current())
            return;
        if (!m_calculationLifecycle.guidance.resuming())
            return;
        if (m_recovery.restoring() && !recoveryCurrent(m_recovery.attempt()))
            return;
        const auto guidance = std::exchange(m_calculationLifecycle.guidance, NavigationRecovery::GuidanceCalculation{});
        const auto fix = m_progressSession.latestFix();
        const bool quickAction = guidance.quickAction();
        if (m_state == Ready) {
            initializeGuidance(guidance.paused(), !quickAction);
            if (!current())
                return;
            if (quickAction)
                emit guidanceRouteChanged();
            if (!current())
                return;
            if (quickAction && fix.isValid()) {
                if (m_calculationLifecycle.live().guiding())
                    updatePosition(fix);
                else
                    m_progressSession.acceptFix(fix);
            }
        } else {
            if (m_calculationLifecycle.calculationFailed(quickAction) == LiveGuidance::FailedCalculation::PublishStopped) {
                emit guidanceChanged();
                if (!current())
                    return;
            }
            if (m_recovery.complete(NavigationRecovery::Session::Completion::CalculationFailed,
                                    m_settings && m_settings->contains(NavigationRecovery::activeRouteKey),
                                    m_result.m_route.error)) {
                emit resumePendingChanged();
            }
        }
    };

    auto completion = m_calculationLifecycle.classifyCompletion(!result.error.isEmpty());
    if (completion.outcome == CalculationLifecycle::Outcome::Rollback) {
        rollbackArrival(std::move(*completion.previous), result.error);
        return;
    }
    if (completion.outcome == CalculationLifecycle::Outcome::Reroute) {
        finishReroute(result);
        return;
    }

    installResult();
}

void RoutePlanner::finishReroute(RouteProvider::Route route)
{
    const auto guidanceGeneration = m_calculationLifecycle.live().publication();
    const auto publication = m_resultPublication;
    const auto calculationGeneration = m_calculationLifecycle.scheduler.generation();
    const QPointer<RoutePlanner> alive(this);
    const auto current = [&] {
        return alive && alive->m_resultPublication == publication
            && alive->m_calculationLifecycle.live().publication() == guidanceGeneration
            && alive->m_calculationLifecycle.scheduler.generation() == calculationGeneration;
    };
    auto completion = m_calculationLifecycle.reroute.complete(m_progressSession.passed(), m_calculationLifecycle.scheduler.generation());
    if (completion.outcome == RerouteLifecycle::Completion::Obsolete) {
        // A changed target list must not inherit the obsolete request's delay.
        updatePosition(m_progressSession.latestFix());
        return;
    }
    if (m_calculationLifecycle.reroute.needsEmptyRouteError(route))
        route.error = tr("Empty route calculated.");
    const QString failure = route.error;
    m_calculationLifecycle.reroute.decide(completion, route, m_progressSession.latestFix(), m_progressSession.passed());
    if (completion.outcome == RerouteLifecycle::Completion::Install) {
        m_result.installReroute(std::move(route));
        m_progressSession.reroute(m_result.m_route, m_planning.targets.allStops(), m_calculationLifecycle.reroute.requestedStops());
        setRouteEdge(-1);
        if (!current())
            return;
        m_announcements.reset();
        resetRouteWarnings();
        emit stopSpeaking();
        if (!current())
            return;
        emit routeCalculationSucceeded();
        if (!current())
            return;
        emit routeChanged();
        if (!current())
            return;
        m_deviationAnnouncements.reset();
        if (m_announcements.recalculationDue(m_progressSession.latestFix().timestamp().toMSecsSinceEpoch(), completion.againstMovement))
            announceRoute(true);
        if (!current())
            return;
    }
    updatePosition(m_progressSession.latestFix());
    if (current() && !failure.isEmpty() && m_calculationLifecycle.live().guiding()
        && m_calculationLifecycle.reroute.mayReport(completion, m_progressSession.passed(), m_calculationLifecycle.scheduler.generation()))
        emit rerouteFailed(failure);
}
