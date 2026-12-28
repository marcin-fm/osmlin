#include "routing/RoutePlanner.h"

void RoutePlanner::startGuidance()
{
    const auto transition = m_calculationLifecycle.startGuidance(m_state == Ready, publicTransport());
    if (transition == LiveGuidance::Start::Ignore)
        return;
    ++m_resultPublication;
    if (transition == LiveGuidance::Start::Initialize) {
        initializeGuidance(false);
        return;
    }

    const QPointer<RoutePlanner> alive(this);
    const auto publication = m_resultPublication;
    const auto current = [&] { return alive && alive->m_resultPublication == publication; };
    m_calculationLifecycle.resumeGuidance();
    m_presentation.setGuidance(tr("Waiting for your location…"));
    m_announcements.resetRecalculation();
    m_announcements.resetSpeedWarning();
    saveNavigation();
    emit guidanceChanged();
    if (!current())
        return;
    emit guidanceResumed();
    if (!current())
        return;
    if (m_calculationLifecycle.live().guiding() && m_progressSession.latestFix().isValid())
        updatePosition(m_progressSession.latestFix());
}

void RoutePlanner::initializeGuidance(bool paused, bool restarting)
{
    const QPointer<RoutePlanner> alive(this);
    const auto publication = m_resultPublication;
    const auto current = [&] { return alive && alive->m_resultPublication == publication; };
    m_calculationLifecycle.beginInitialization();
    resetGpsObservation();
    m_lastSpokenAt = QDateTime::currentMSecsSinceEpoch();
    setArrivalPending(false);
    if (!current())
        return;
    m_avoidedRoads.discardLookup();
    m_progressSession.initialize(m_result.m_route, m_planning.targets.allStops());
    m_trackFollowing.approachState().checkpoint(m_result.m_route.distance);
    m_announcements.reset();
    m_announcements.resetSpeedWarning();
    m_announcements.resetRecalculation();
    resetRouteWarnings();
    m_deviationAnnouncements.reset();
    emit stopSpeaking();
    if (!current())
        return;
    if (m_recovery.restoring()) {
        if (!recoveryCurrent(m_recovery.attempt()))
            return;
    }
    m_recovery.complete(NavigationRecovery::Session::Completion::GuidanceStarted, false);
    m_progressSession.beginGuidance();
    m_calculationLifecycle.finishInitialization(paused);
    saveNavigation();
    setRouteEdge(-1);
    if (!current())
        return;
    m_presentation.setGuidance(paused ? tr("Navigation paused") : tr("Waiting for your location…"));
    emit guidanceChanged();
    if (!current())
        return;
    if (!paused) {
        if (restarting)
            emit guidanceStarted();
        if (!current())
            return;
        announceRoute(false);
    }
}

void RoutePlanner::pauseGuidance()
{
    pauseGuidanceTransaction();
}

std::optional<quint64> RoutePlanner::pauseGuidanceTransaction()
{
    if (!m_calculationLifecycle.beginPause())
        return m_resultPublication;
    ++m_resultPublication;
    const QPointer<RoutePlanner> alive(this);
    const auto publication = m_resultPublication;
    const auto current = [&] {
        return alive && publication == alive->m_resultPublication;
    };
    resetGpsObservation();
    m_calculationLifecycle.finishPause();
    if (m_presentation.setNavigation({})) {
        emit navigationChanged();
        if (!current())
            return std::nullopt;
    }
    m_presentation.setGuidance(tr("Navigation paused"));
    emit stopSpeaking();
    if (!current())
        return std::nullopt;
    saveNavigation();
    if (!current())
        return std::nullopt;
    emit guidanceChanged();
    if (!current())
        return std::nullopt;
    return publication;
}

void RoutePlanner::setArrivalPending(bool pending)
{
    if (!m_calculationLifecycle.arrival.setPending(pending))
        return;
    emit arrivalPendingChanged();
}

void RoutePlanner::finishArrival()
{
    if (arrivalPending())
        clear();
}

void RoutePlanner::continueAfterArrival()
{
    if (m_calculationLifecycle.arrival.dismiss())
        emit arrivalPendingChanged();
}

void RoutePlanner::recalculateAfterArrival()
{
    if (!m_calculationLifecycle.arrival.begin(m_result, m_planning.targets, m_trackFollowing, m_progressSession))
        return;
    const auto publication = ++m_resultPublication;
    const QPointer<RoutePlanner> alive(this);
    const auto current = [&] { return alive && alive->m_resultPublication == publication; };
    emit arrivalPendingChanged();
    if (!current())
        return;
    if (m_calculationLifecycle.arrival.prepareDeparture(m_planning.targets, m_trackFollowing, m_progressSession)) {
        emit stopsChanged();
        if (!current())
            return;
    }
    m_calculationLifecycle.guidance.afterArrival();
    calculate();
}
