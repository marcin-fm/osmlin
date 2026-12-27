#include <OsmAndCore/GpxDocument.h>

#include "routing/RoutePlanner.h"
#include "tracks/Tracks.h"

#include <QSettings>
#include <QPointer>
#include <utility>

void RoutePlanner::clearNavigation()
{
    if (m_settings)
        m_settings->remove(NavigationRecovery::activeRouteKey);
}

void RoutePlanner::saveNavigation()
{
    if (!m_settings || (!m_liveGuidance.guiding() && !m_liveGuidance.paused()))
        return;
    NavigationRecovery::SavedNavigation state;
    state.profile = m_profileTransaction.router();
    state.paused = m_liveGuidance.paused();
    state.followingTrack = followingTrack();
    if (state.followingTrack) {
        state.trackFile = m_trackFollowing.file();
        state.segment = m_trackFollowing.selection().segment;
        state.route = m_trackFollowing.selection().route;
        state.reverse = m_trackFollowing.selection().reverse;
        state.fromBeginning = m_trackFollowing.fromBeginning();
        state.routeConnections = m_trackFollowing.routeConnections();
        state.connectRoutePointsStraight = m_trackFollowing.connectRoutePointsStraight();
        state.remaining = m_trackFollowing.approachState().savedRemaining();
        if (!m_planning.targets.destinationSet() && !m_result.m_route.points.isEmpty())
            state.trackDestination = m_result.m_route.points.constLast();
    }
    if (m_planning.targets.destinationSet()) {
        state.destination = m_planning.targets.end();
        state.stops = m_progressSession.remainingStops(m_planning.targets.allStops());
    }
    const auto saved = NavigationRecovery::serialize(state);
    if (!saved) {
        clearNavigation();
        return;
    }
    m_settings->setValue(NavigationRecovery::activeRouteKey, *saved);
    m_settings->sync();
}

void RoutePlanner::restoreNavigation(Tracks *tracks, const QGeoPositionInfo &fix)
{
    if (!m_recovery.pending() || !m_settings)
        return;
    const QPointer<RoutePlanner> alive(this);
    const auto value = m_settings->value(NavigationRecovery::activeRouteKey);
    m_recovery.begin(tracks, fix, value);
    const auto attempt = m_recovery.attempt();
    const auto current = [&] { return alive && alive->recoveryCurrent(attempt); };
    const auto saved = value.toMap();
    auto assessment = NavigationRecovery::assess(saved, tracks, fix, !m_maps.isEmpty());
    const auto profile = saved.value(QStringLiteral("profile")).toString();
    const auto file = saved.value(QStringLiteral("track")).toString();
    const auto destination = saved.value(QStringLiteral("destination"));
    auto document = std::move(assessment.document);
    QString problem;
    switch (assessment.problem) {
    case NavigationRecovery::Problem::None: break;
    case NavigationRecovery::Problem::Invalid: problem = tr("Saved navigation data is invalid."); break;
    case NavigationRecovery::Problem::TrackUnavailable: problem = tr("The saved track is unavailable."); break;
    case NavigationRecovery::Problem::WaitingForLocation: problem = tr("Waiting for your location."); break;
    case NavigationRecovery::Problem::TrackCannotOpen: problem = tr("The saved track could not be opened."); break;
    case NavigationRecovery::Problem::OfflineMapsUnavailable: problem = tr("Offline maps are unavailable."); break;
    }
    if (!current())
        return;
    if (m_recovery.report(problem, assessment.blocked)) {
        emit resumePendingChanged();
        if (!current())
            return;
    }
    if (!m_recovery.accept())
        return;
    emit resumePendingChanged();
    if (!current())
        return;
    m_recovery.startRestore();
    if (!resetNavigation(Reset::Restore) || !current())
        return;
    applyProfile(profile, true);
    if (!current())
        return;
    // Retry can pass a reference to the session's last fix. Use our snapshot
    // even if a signal handler updates the planner's location.
    const auto start = m_recovery.fix();
    if (document) {
        RouteProvider::TrackSelection selection{std::move(document),
            saved.value(QStringLiteral("segment")).toInt(), saved.value(QStringLiteral("route")).toInt(),
            saved.value(QStringLiteral("reverse")).toBool()};
        selection.connectRoutePointsStraight = saved.value(QStringLiteral("connectRoutePointsStraight"), false).toBool();
        m_trackFollowing.loadPolicy(
            saved.value(QStringLiteral("fromBeginning"), m_trackFollowing.fromBeginning()).toBool(),
            saved.value(QStringLiteral("routeConnections"), m_trackFollowing.routeConnections()).toBool(),
            m_trackFollowing.recalculateReverse());
        emit trackFromBeginningChanged();
        if (!current())
            return;
        emit trackRouteConnectionsChanged();
        if (!current())
            return;
        m_trackFollowing.replace(std::move(selection), start);
        m_trackFollowing.setFile(file);
        m_trackFollowing.approachState().restoreRemaining(saved.value(QStringLiteral("remaining")));
    } else {
        m_planning.targets.chooseStart({start.coordinate().longitude(), start.coordinate().latitude()});
    }
    if (!followingTrack() || saved.value(QStringLiteral("trackTargets")).toBool()) {
        m_planning.targets.chooseEnd(destination.toPointF());
        for (const auto &stop : saved.value(QStringLiteral("stops")).toList())
            m_planning.targets.appendWaypoint(stop.toPointF());
        emit stopsChanged();
        if (!current())
            return;
    }
    if (followingTrack()) {
        emit trackSelectionChanged();
        if (!current())
            return;
        emit trackChanged();
        if (!current())
            return;
        emit trackConnectRoutePointsStraightChanged();
        if (!current())
            return;
    }
    m_calculationLifecycle.guidance.restore(saved.value(QStringLiteral("paused")).toBool());
    calculate();
}

bool RoutePlanner::recoveryCurrent(quint64 attempt)
{
    if (m_recovery.attempt() != attempt || !m_recovery.assessing())
        return false;
    if (m_recovery.matches(*m_settings))
        return true;
    interruptRecovery();
    return false;
}

bool RoutePlanner::interruptRecovery()
{
    // A profile override or an external edit yields to the user. Automatic
    // location/map updates must not immediately undo their choice.
    const bool restoring = m_recovery.restoring();
    const bool notify = m_recovery.interrupt(m_settings->contains(NavigationRecovery::activeRouteKey));
    const QPointer<RoutePlanner> alive(this);
    const auto attempt = m_recovery.attempt();
    if (restoring)
        return resetNavigation(Reset::Restore) && m_recovery.attempt() == attempt;
    const auto publication = m_resultPublication;
    if (notify)
        emit resumePendingChanged();
    return alive && m_recovery.attempt() == attempt && publication == m_resultPublication;
}

void RoutePlanner::resumeSavedNavigation()
{
    if (!m_recovery.requestResume())
        return;
    restoreNavigation(m_recovery.tracks(), m_recovery.fix());
}

void RoutePlanner::discardSavedNavigation()
{
    if (m_recovery.pending())
        clear();
}

void RoutePlanner::stopGuidance()
{
    // Before a result is available there is no complete plan to leave on
    // screen. Discard partially restored targets and the pending calculation.
    resetNavigation(m_recovery.restoring() && m_state != Ready && m_state != Failed
                        ? Reset::Clear : Reset::Stop);
}

void RoutePlanner::clear()
{
    resetNavigation(Reset::Clear);
}

bool RoutePlanner::resetNavigation(Reset mode)
{
    const bool clearRoute = mode == Reset::Clear || mode == Reset::Restore;
    const bool preserve = mode == Reset::Restore || (mode == Reset::Replan && m_recovery.pending());
    // Stopping guidance leaves ordinary planning in progress. This includes
    // the interval between a worker finishing and its replacement starting.
    // A new plan, clear or cancelled resume always supersedes admission.
    const auto calculation = m_liveGuidance.beginReset(mode == Reset::Stop, clearRoute,
                                                       m_state == Calculating, m_calculationLifecycle.guidance.resuming());
    if (calculation != LiveGuidance::ResetCalculation::PreservePlanning)
        ++m_resultPublication;
    const auto publication = m_resultPublication;
    const auto installation = m_recovery.installation();
    const auto router = m_profileTransaction.routerRevision();
    const QPointer<RoutePlanner> alive(this);
    const auto current = [&] { return alive && alive->m_resultPublication == publication; };
    const auto saved = m_settings ? m_settings->value(NavigationRecovery::activeRouteKey) : QVariant();
    const bool editing = clearRoute && m_planning.draft.active();
    const bool arrived = arrivalPending();
    const bool resuming = m_calculationLifecycle.guidance.resuming();
    const bool guidanceActive = m_liveGuidance.guiding() || m_liveGuidance.paused();
    const bool trim = (m_liveGuidance.guiding() || m_liveGuidance.paused()) && m_progressSession.passed() > 0;
    const bool track = clearRoute && followingTrack();
    const bool stopsRemoved = (clearRoute && !m_planning.targets.allStops().isEmpty()) || trim;
    const auto previous = m_state;

    // Commit the entire stop before the first synchronous observer. A nested
    // route can take over publication without inheriting half of the old one.
    if (editing)
        m_planning.draft.clear();
    m_calculationLifecycle.cancel(calculation == LiveGuidance::ResetCalculation::Cancel);
    resetGpsObservation();
    if (!preserve)
        m_recovery.cancel();
    if (calculation == LiveGuidance::ResetCalculation::Cancel) {
        m_calculation.cancelPendingAndDiscard();
        if (m_state == Calculating || clearRoute)
            m_state = Idle;
    }
    if (trim || clearRoute) {
        if (clearRoute)
            m_planning.targets.clearItinerary();
        else
            m_planning.targets.retainStops(stops());
        m_progressSession.resetStops();
    }
    const auto presentation = m_presentation.reset(guidanceActive);
    if (presentation.guidance) {
        m_liveGuidance.reset();
        m_calculationLifecycle.reroute.cancel(m_calculation);
    }
    if (clearRoute) {
        m_waitingForLinkedRouteFix = false;
        m_trackFollowing.clear();
        m_result.clear();
        m_alarmGuidance.clearIndex();
    }

    using Signal = void (RoutePlanner::*)();
    const auto publish = [&](bool changed, Signal signal) {
        if (changed)
            (this->*signal)();
        return current();
    };
    if (!publish(editing, &RoutePlanner::draftStopsChanged)
        || !publish(editing && !m_planning.draft.active(), &RoutePlanner::draftEndpointsChanged)
        || !publish(arrived, &RoutePlanner::arrivalPendingChanged)
        || !publish(installation == m_recovery.installation(), &RoutePlanner::resumePendingChanged))
        return false;
    // Observers expect the old key during the cancellation notification. A
    // reload, even of identical data, transfers ownership of that key.
    if (!preserve && installation == m_recovery.installation() && m_settings) {
        if (m_settings->value(NavigationRecovery::activeRouteKey) == saved)
            clearNavigation();
        else if (m_recovery.interrupt(m_settings->contains(NavigationRecovery::activeRouteKey))
                 && !publish(true, &RoutePlanner::resumePendingChanged))
            return false;
    }
    return publish(resuming && previous == Calculating, &RoutePlanner::stateChanged)
        && publish(trim, &RoutePlanner::stopsChanged)
        && publish(presentation.edge, &RoutePlanner::routeEdgeChanged)
        && publish(presentation.guidance, &RoutePlanner::stopSpeaking)
        && publish(presentation.navigation, &RoutePlanner::navigationChanged)
        && publish(presentation.guidance, &RoutePlanner::guidanceChanged)
        && publish(track, &RoutePlanner::trackSelectionChanged)
        && publish(track, &RoutePlanner::trackChanged)
        && publish(stopsRemoved && !trim, &RoutePlanner::stopsChanged)
        && publish(previous != m_state && !(resuming && previous == Calculating), &RoutePlanner::stateChanged)
        && publish(clearRoute, &RoutePlanner::routeChanged)
        && publish(clearRoute, &RoutePlanner::nextTargetChanged)
        // A settings reload owns the saved journey, but the live route still
        // needs its new calculation if neither it nor its router was replaced.
        && (installation == m_recovery.installation()
            || (mode == Reset::Replan && router == m_profileTransaction.routerRevision()));
}

bool RoutePlanner::followTrack(Tracks *tracks, int row, int segment, int route, const QGeoPositionInfo &fix,
                               quint64 *acceptedRevision)
{
    return followTrack({tracks ? tracks->document(row) : nullptr, segment, route}, fix,
                       tracks ? tracks->fileName(row) : QString(), acceptedRevision);
}

bool RoutePlanner::followTrack(RouteProvider::TrackSelection selection, const QGeoPositionInfo &fix)
{
    return followTrack(std::move(selection), fix, {});
}

bool RoutePlanner::followTrack(RouteProvider::TrackSelection selection, const QGeoPositionInfo &fix,
                               const QString &file, quint64 *acceptedRevision)
{
    selection.recalculateReverseRoute = m_trackFollowing.recalculateReverse();
    if (!RouteProvider::hasNavigableTrackSelection(selection))
        return false;
    if (!resetNavigation(Reset::Clear))
        return false;
    const QPointer<RoutePlanner> alive(this);
    const auto beforeProfile = m_trackFollowing.selectionRevision();
    if (publicTransport())
        setProfile(QStringLiteral("pedestrian"));
    if (!alive || alive->m_trackFollowing.selectionRevision() != beforeProfile)
        return false;
    m_trackFollowing.replace(std::move(selection), fix);
    m_trackFollowing.setFile(file);
    const auto selectionRevision = m_trackFollowing.selectionRevision();
    // Acceptance survives replacement, but only this revision may present it.
    if (acceptedRevision)
        *acceptedRevision = selectionRevision;
    const auto selectionCurrent = [&] {
        return alive && alive->m_trackFollowing.selectionRevision() == selectionRevision;
    };
    emit trackSelectionChanged();
    if (!selectionCurrent())
        return true;
    emit trackChanged();
    if (!selectionCurrent())
        return true;
    emit trackConnectRoutePointsStraightChanged();
    if (selectionCurrent())
        calculate();
    return true;
}
