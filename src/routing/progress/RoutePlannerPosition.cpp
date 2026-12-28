#include "routing/RoutePlanner.h"

#include <QPointer>

#include <algorithm>

void RoutePlanner::updatePosition(const QGeoPositionInfo &position, bool estimated)
{
    const auto fix = position;
    const QPointer<RoutePlanner> alive(this);
    const auto revision = ++m_positionRevision;
    const auto publication = m_resultPublication;
    const auto generation = m_calculationLifecycle.live().publication();
    const auto current = [&] {
        return alive && alive->m_positionRevision == revision
            && alive->m_resultPublication == publication && alive->m_calculationLifecycle.live().publication() == generation;
    };
    if (!estimated && m_waitingForLinkedRouteFix && fix.isValid())
        choosePoint({fix.coordinate().longitude(), fix.coordinate().latitude()});
    if (!current())
        return;
    if (!fix.isValid())
        return;
    if (m_calculationLifecycle.quickActionGuidance()) {
        if (!estimated && (m_simulatedNavigation || isRoutingFixAccurate(fix)))
            m_progressSession.acceptFix(fix);
        return;
    }
    m_gpsObservation.observe(fix, estimated);
    if (m_calculationLifecycle.live().paused() && !estimated && (m_simulatedNavigation || isRoutingFixAccurate(fix)))
        m_progressSession.acceptFix(fix);
    if (!m_calculationLifecycle.live().guiding())
        return;

    // OsmAndLocationProvider only schedules loss checks and announces recovery
    // for measured fixes with absent accuracy or horizontal accuracy below 50 m.
    const bool accurateForGpsStatus = isRoutingFixAccurate(fix);
    if (!estimated && !m_simulatedNavigation && accurateForGpsStatus) {
        m_gpsObservation.schedule(fix, [this] {
            if (m_progressSession.measured().remaining > 0 && speakGpsStatus() && !voiceMuted()
                && voiceProvider() != QStringLiteral("disabled"))
                announceCommand(tr("GPS signal recovered."), QStringLiteral("location_recovered"));
        }, [alive, revision, publication, generation] {
            return alive && alive->m_positionRevision == revision
                && alive->m_resultPublication == publication && alive->m_calculationLifecycle.live().publication() == generation;
        });
        if (!current())
            return;
    }
    if (!estimated && !m_simulatedNavigation && !accurateForGpsStatus)
        return;
    const auto progress = m_progressSession.advance(fix, estimated, m_result.m_route,
                                                      arrivalRadius(), routeRecalculationDistance());
    const auto previousPassedStops = m_progressSession.passed();
    if (!progress.offRoute) {
        if (!estimated && m_presentation.advanceEdge(progress.matchedEdge))
            emit routeEdgeChanged();
        if (!current())
            return;
        if (followingTrack()) {
            // Persist measured progress even within the same edge: a long GPX
            // segment may otherwise resume far behind the last position.  An
            // estimated fix must never replace the last measured checkpoint.
            if (!estimated) {
                m_trackFollowing.approachState().checkpoint(progress.remaining);
                saveNavigation();
            }
        }
        m_progressSession.observeStops(progress.passedStops, estimated, false);
    }
    if (m_progressSession.passed() != previousPassedStops)
        saveNavigation();
    if (m_progressSession.passed() != previousPassedStops) {
        emit nextTargetChanged();
        if (!current())
            return;
        emit stopsChanged();
        if (!current())
            return;
        emit intermediateArrived();
        if (!current())
            return;
    }
    // Stops are stored as coordinates only, so there is no speakable point name.
    // Combine simultaneous arrivals: stopping speech for the destination or a
    // subsequent maneuver must not interrupt the intermediate announcement.
    QStringList arrivals;
    QVariantList arrivalCommands;
    if (!voiceMuted() && voiceProvider() != QStringLiteral("disabled")) {
        for (auto i = previousPassedStops; i < m_progressSession.passed(); ++i) {
            arrivals.append(tr("Intermediate destination reached."));
            arrivalCommands << QVariantMap{{QStringLiteral("name"), QStringLiteral("reached_intermediate")},
                                           {QStringLiteral("args"), QVariantList{QString()}}};
        }
        if (progress.arrived) {
            arrivals.append(tr("You have arrived."));
            arrivalCommands << QVariantMap{{QStringLiteral("name"), QStringLiteral("reached_destination")},
                                           {QStringLiteral("args"), QVariantList{QString()}}};
        }
    }
    if (progress.arrived) {
        clearNavigation();
        m_calculationLifecycle.arrive();
        if (m_progressSession.passed() > 0) {
            m_planning.targets.retainStops(m_progressSession.remainingStops(m_planning.targets.allStops()));
            m_progressSession.resetStops();
            emit stopsChanged();
            if (!current())
                return;
        }
        setRouteEdge(-1);
        if (!current())
            return;
        emit stopSpeaking();
        if (!current())
            return;
        if (m_calculationLifecycle.live().arrivalConfirmation(publicTransport(), m_planning.targets.destinationSet() || followingTrack())
            == LiveGuidance::Arrival::Confirm)
            setArrivalPending(true);
        if (!current())
            return;
    } else if (m_calculationLifecycle.reroute.begin(estimated, progress.offRoute, offRouteRecalculation(),
                               progress.wrongDirection, wrongDirectionRecalculation(),
                               m_profileTransaction.router() == RouteProvider::aircraftProfile, m_calculationLifecycle.scheduler)) {
        const auto location = fix.coordinate();
        startCalculation(QPointF(location.longitude(), location.latitude()));
        if (!current())
            return;
    }
    const auto guidance = guidanceText(progress);
    if (!estimated)
        m_announcements.observeRouteFollowing(fix.timestamp().toMSecsSinceEpoch(),
            !progress.arrived && !progress.offRoute && !progress.wrongDirection && !m_calculationLifecycle.reroute.active());
    if (!arrivals.isEmpty()) {
        const auto text = arrivals.join(QLatin1Char(' '));
        if (voiceProvider().startsWith(QLatin1String("recorded:")))
            emit speakCommands(text, arrivalCommands);
        else
            emit speak(text);
        if (!current())
            return;
    }
    if (!estimated && !progress.arrived)
        announceDeviation(progress, fix.timestamp().toMSecsSinceEpoch());
    if (!current())
        return;
    if (progress.turnAround && !progress.arrived && !m_turnAroundAnnounced
        && m_profileTransaction.router() != RouteProvider::aircraftProfile && !m_calculationLifecycle.reroute.active()
        && !voiceMuted() && voiceProvider() != QStringLiteral("disabled")) {
        m_turnAroundAnnounced = true;
        emit stopSpeaking();
        if (!current())
            return;
        announceCommand(tr("Make a U-turn when possible."), QStringLiteral("make_ut_wp"));
        if (!current())
            return;
    } else if (!estimated && !progress.turnAround) {
        m_turnAroundAnnounced = false;
    }
    if (m_progressSession.passed() == previousPassedStops && !progress.arrived && !progress.offRoute
        && !progress.wrongDirection && !progress.turnAround && !m_calculationLifecycle.reroute.active()) {
        announce(progress, fix);
        if (!current())
            return;
        announceWarnings(progress, fix);
        if (!current())
            return;
        if (!estimated)
            emit measuredRouteProgress(fix);
        if (!current())
            return;
    }
    updateNavigation(progress, fix);
    if (!current())
        return;
    if (m_presentation.setGuidance(guidance, progress.arrived)) {
        emit guidanceChanged();
    }
}
