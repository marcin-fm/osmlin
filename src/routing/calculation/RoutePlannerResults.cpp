#include "routing/RoutePlanner.h"

#include <QSettings>
#include <utility>

void RoutePlanner::acceptCalculationResult(const RouteProvider::Route &result)
{
    const auto rollbackArrival = [&](ArrivalRecalculation::Snapshot snapshot, const QString &error) {
        m_result.rollbackArrival(std::move(snapshot.route), std::move(snapshot.alternatives));
        const bool stopsChangedDuringRecalculation = m_planning.targets.restoreDeparture(snapshot.start, std::move(snapshot.stops));
        m_trackFollowing.approachState().replaceStart(snapshot.trackStart);
        m_guidanceCalculation.rollbackArrival();
        m_arrivalRecalculation.setError(error);
        const auto generation = m_arrivalRecalculation.publicationGeneration();
        const auto guidanceGeneration = m_liveGuidance.publication();
        const QPointer<RoutePlanner> alive(this);
        setState(Ready);
        if (!alive || !alive->m_arrivalRecalculation.publicationCurrent(generation)
            || alive->m_liveGuidance.publication() != guidanceGeneration)
            return;
        emit routeChanged();
        if (!alive || !alive->m_arrivalRecalculation.publicationCurrent(generation)
            || alive->m_liveGuidance.publication() != guidanceGeneration)
            return;
        if (stopsChangedDuringRecalculation)
            emit stopsChanged();
        if (!alive || !alive->m_arrivalRecalculation.publicationCurrent(generation)
            || alive->m_liveGuidance.publication() != guidanceGeneration)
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
        if (!m_guidanceCalculation.resuming())
            return;
        if (m_recovery.restoring() && !recoveryCurrent(m_recovery.attempt()))
            return;
        const auto guidance = std::exchange(m_guidanceCalculation, NavigationRecovery::GuidanceCalculation{});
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
                if (m_liveGuidance.guiding())
                    updatePosition(fix);
                else
                    m_progressSession.acceptFix(fix);
            }
        } else {
            if (m_liveGuidance.calculationFailed(quickAction) == LiveGuidance::FailedCalculation::PublishStopped) {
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

    auto arrival = m_arrivalRecalculation.complete(!result.error.isEmpty());
    if (arrival.outcome == ArrivalRecalculation::Outcome::Rollback) {
        rollbackArrival(std::move(*arrival.previous), result.error);
        return;
    }
    if (m_reroute.active()) {
        finishReroute(result);
        return;
    }

    installResult();
}

void RoutePlanner::finishReroute(RouteProvider::Route route)
{
    const auto guidanceGeneration = m_liveGuidance.publication();
    const auto publication = m_resultPublication;
    const auto calculationGeneration = m_calculation.generation();
    const QPointer<RoutePlanner> alive(this);
    const auto current = [&] {
        return alive && alive->m_resultPublication == publication
            && alive->m_liveGuidance.publication() == guidanceGeneration
            && alive->m_calculation.generation() == calculationGeneration;
    };
    auto completion = m_reroute.complete(m_progressSession.passed(), m_calculation.generation());
    if (completion.outcome == RerouteLifecycle::Completion::Obsolete) {
        // A changed target list must not inherit the obsolete request's delay.
        updatePosition(m_progressSession.latestFix());
        return;
    }
    if (m_reroute.needsEmptyRouteError(route))
        route.error = tr("Empty route calculated.");
    const QString failure = route.error;
    m_reroute.decide(completion, route, m_progressSession.latestFix(), m_progressSession.passed());
    if (completion.outcome == RerouteLifecycle::Completion::Install) {
        m_result.installReroute(std::move(route));
        m_progressSession.reroute(m_result.m_route, m_planning.targets.allStops(), m_reroute.requestedStops());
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
    if (current() && !failure.isEmpty() && m_liveGuidance.guiding()
        && m_reroute.mayReport(completion, m_progressSession.passed(), m_calculation.generation()))
        emit rerouteFailed(failure);
}
