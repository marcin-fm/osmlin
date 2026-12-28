#include <OsmAndCore/QtExtensions.h>

#include "MapViewTest.h"
#include "fixtures/MapDownloadFixtures.h"
#include "mapview/routing/TrackTargetTest.h"
#include "routing/RoutePlanner.h"
#include "routing/RouteProgress.h"
#include "routing/RouteProvider.h"
#include "routing/announcements/RecordedVoice.h"

#include <QGeoPositionInfo>
#include <QSettings>
#include <QTemporaryDir>
#include <QtTest>

namespace {
RouteProvider::Route intermediateTurnRoute()
{
    RouteProvider::Route route{
        {{0, 0}, {0.003, 0}, {0.003, 0.003}},
        {{{0, 0}, QStringLiteral("Head east"), 334, 0},
         {{0.003, 0}, QStringLiteral("Turn left"), 334, 1}}};
    route.stopIndices = {1};
    route.edgeTimes = {60, 300};
    return route;
}

QGeoPositionInfo progressFix(double lon, double lat, double bearing)
{
    QGeoPositionInfo result({lat, lon}, QDateTime::currentDateTimeUtc());
    result.setAttribute(QGeoPositionInfo::HorizontalAccuracy, 10);
    result.setAttribute(QGeoPositionInfo::Direction, bearing);
    return result;
}
}

void TrackTargetTest::recalculatesFirstNodeDeviationWhenEnabled()
{
    const auto route = intermediateTurnRoute();
    // The first-node deviation obeys the same recalculation preference as
    // deviations after the route has advanced.
    RoutePlanner planner;
    planner.m_result.m_route = route;
    planner.m_planning.targets.m_destinationSet = true;
    planner.m_planning.targets.m_end = route.points.last();
    planner.m_state = RoutePlanner::Ready;
    planner.setRouteRecalculationDistance(20);
    planner.setWrongDirectionRecalculation(false);
    planner.setOffRouteRecalculation(false);
    planner.startGuidance();
    const auto firstFix = progressFix(0.00027, 0, 90);
    planner.updatePosition(firstFix);
    QCOMPARE(planner.m_progressSession.latest().currentNode, qsizetype(0));
    QVERIFY(planner.m_progressSession.latest().offRoute);
    QCOMPARE(planner.guidance(), QStringLiteral("Off route"));

    planner.setOffRouteRecalculation(true);
    planner.updatePosition(firstFix);
    QCOMPARE(planner.guidance(), QStringLiteral("Recalculating route…"));
}

void MapViewTest::tracksRouteProgress()
{
    const auto route = intermediateTurnRoute();
    // Exercise the planner transitions, not just the geometry counter.
    QTemporaryDir navigationDirectory;
    QVERIFY(navigationDirectory.isValid());
    QSettings navigationSettings(navigationDirectory.filePath(QStringLiteral("route.ini")), QSettings::IniFormat);
    {
        RouteAnnouncements timing;
        const auto limit = int(RouteProvider::profileSpeed(QStringLiteral("car")) * 22);
        QVERIFY(!timing.intermediateTurnArrival(0, 2 * limit + 2, QStringLiteral("car"), RouteAnnouncements::Prepare));
        QVERIFY(timing.intermediateTurnArrival(0, 2 * limit + 1, QStringLiteral("car"), RouteAnnouncements::Prepare));
        QVERIFY(!timing.intermediateTurnArrival(0, 200, QStringLiteral("car"), RouteAnnouncements::Approach));
        QVERIFY(timing.intermediateTurnArrival(0, 200, QStringLiteral("car"), RouteAnnouncements::Approach, true));
        QVERIFY(!timing.intermediateTurnArrival(0, 200, QStringLiteral("car"), RouteAnnouncements::Approach));
        QVERIFY(timing.intermediateTurnArrival(1, 200, QStringLiteral("car"), RouteAnnouncements::Approach));
        timing.reset();
        QVERIFY(timing.intermediateTurnArrival(0, 200, QStringLiteral("car"), RouteAnnouncements::Approach));
        timing.update(0, 200, 12.5, QStringLiteral("car"), false);
        QVERIFY(timing.intermediateTurnArrival(0, 200, QStringLiteral("car"), RouteAnnouncements::Approach));
        timing.update(1, 200, 12.5, QStringLiteral("car"), false);
        timing.update(0, 200, 12.5, QStringLiteral("car"), false);
        QVERIFY(timing.intermediateTurnArrival(0, 200, QStringLiteral("car"), RouteAnnouncements::Approach));

        RoutePlanner turnStop;
        turnStop.setAvailableVoiceEngines({QStringLiteral("recorded:en_0.voice.zip")});
        turnStop.setVoiceProvider(QStringLiteral("recorded:en_0.voice.zip"));
        turnStop.m_result.m_route.points = {{0, 0}, {0.0045, 0}, {0.006, 0}};
        turnStop.m_result.m_route.steps = {{{0.0045, 0}, QStringLiteral("Turn left"), 500, 1, QStringLiteral("TL")}};
        turnStop.m_result.m_route.stopIndices = {1};
        turnStop.m_progressSession.matcher().reset(turnStop.m_result.m_route, {{0.0045, 0}});
        QGeoPositionInfo moving(QGeoCoordinate(0, 0), QDateTime::currentDateTimeUtc());
        moving.setAttribute(QGeoPositionInfo::GroundSpeed, 25);
        const auto atTurn = turnStop.m_progressSession.matcher().advance(moving, turnStop.m_result.m_route, 12);
        QVERIFY(atTurn.guidanceIntermediate);
        QSignalSpy recordedTurn(&turnStop, &RoutePlanner::speakCommands);
        turnStop.announce(atTurn, moving);
        QCOMPARE(recordedTurn.size(), 1);
        turnStop.announce(atTurn, moving, true);
        QCOMPARE(recordedTurn.size(), 2);
        const auto repeatedCommands = recordedTurn.last().at(1).toList();
        QCOMPARE(repeatedCommands.size(), 2);
        QCOMPARE(repeatedCommands.last().toMap().value(QStringLiteral("name")).toString(),
                 QStringLiteral("and_arrive_intermediate"));
        QVERIFY(recordedTurn.last().first().toString().contains(QStringLiteral("intermediate destination")));
        turnStop.announce(atTurn, moving);
        QCOMPARE(recordedTurn.size(), 2);
        const auto recordedCommands = recordedTurn.first().at(1).toList();
        QCOMPARE(recordedCommands.size(), 2);
        QCOMPARE(recordedCommands.at(0).toMap().value(QStringLiteral("name")).toString(), QStringLiteral("turn"));
        QCOMPARE(recordedCommands.at(1).toMap().value(QStringLiteral("name")).toString(), QStringLiteral("and_arrive_intermediate"));
        QVERIFY(recordedTurn.first().first().toString().contains(QStringLiteral("intermediate destination")));
        QTemporaryDir voiceDirectory;
        QVERIFY(voiceDirectory.isValid());
        QVERIFY(MapDownloadFixtures::writeFile(voiceDirectory.filePath(QStringLiteral("en_0.voice.zip")),
            MapDownloadFixtures::archiveBytes({
                {"en_tts.js", "function setMode(m){} function setMetricConst(m){} "
                              "function turn(){return 'turn.ogg';} "
                              "function and_arrive_intermediate(){return 'missing.ogg';}"},
                {"turn.ogg", "audio"}})));
        RecordedVoice voice(voiceDirectory.path());
        QSignalSpy started(&voice, &RecordedVoice::clipStarted);
        const bool dispatched = voice.dispatchCommands(turnStop.voiceProvider(), false, false,
                                                        UnitFormatter::KilometersMeters, recordedCommands);
        QVERIFY(!dispatched);
        QVERIFY(started.isEmpty());
        // main.cpp speaks the supplied text when dispatchCommands rejects.
        const auto fallbackText = dispatched ? QString() : recordedTurn.first().first().toString();
        QVERIFY(fallbackText.contains(QStringLiteral("Turn left")));
        QVERIFY(fallbackText.contains(QStringLiteral("intermediate destination")));
        turnStop.announce(atTurn, moving);
        QCOMPARE(recordedTurn.size(), 2);

        // Unknown recorded maneuver falls back to complete text, including arrival.
        turnStop.m_result.m_route.steps[0].turn = QStringLiteral("unsupported");
        turnStop.m_progressSession.matcher().reset(turnStop.m_result.m_route, {{0.0045, 0}});
        turnStop.m_announcements.reset();
        QSignalSpy fallbackSpeech(&turnStop, &RoutePlanner::speak);
        turnStop.announce(turnStop.m_progressSession.matcher().advance(moving, turnStop.m_result.m_route, 12), moving);
        QCOMPARE(fallbackSpeech.size(), 1);
        QVERIFY(fallbackSpeech.first().first().toString().contains(QStringLiteral("intermediate destination")));
    }
    // Neither projected arrival nor a measured off-route fix consumes the stop.
    {
        RoutePlanner projected;
        projected.m_result.m_route = route;
        projected.m_planning.targets.m_stops = {{0.003, 0}};
        projected.m_state = RoutePlanner::Ready;
        projected.setVoiceMuted(true);
        projected.setOffRouteRecalculation(false);
        projected.setWrongDirectionRecalculation(false);
        QSignalSpy intermediate(&projected, &RoutePlanner::intermediateArrived);
        projected.startGuidance();
        projected.updatePosition(progressFix(0.003, 0.001, 0), true);
        QCOMPARE(projected.stops(), QList<QPointF>({{0.003, 0}}));
        QVERIFY(intermediate.isEmpty());
        const auto away = progressFix(0.003, 0.02, 0);
        projected.updatePosition(away);
        QCOMPARE(projected.m_progressSession.latestFix(), away);
        QVERIFY(projected.m_progressSession.latest().offRoute);
        QCOMPARE(projected.stops(), QList<QPointF>({{0.003, 0}}));
        QVERIFY(intermediate.isEmpty());
        projected.updatePosition(progressFix(0.003, 0.001, 0));
        QVERIFY(projected.stops().isEmpty());
        QCOMPARE(intermediate.count(), 1);
    }
    // Each accepted replacement reports progress relative to its own route.
    {
        RoutePlanner rerouted;
        rerouted.m_result.m_route.points = {{0, 0}, {0.003, 0}, {0.006, 0}, {0.009, 0}, {0.012, 0}};
        rerouted.m_result.m_route.stopIndices = {1, 2, 3};
        rerouted.m_planning.targets.m_stops = {{0.003, 0}, {0.006, 0}, {0.009, 0}};
        rerouted.m_state = RoutePlanner::Ready;
        rerouted.setVoiceMuted(true);
        rerouted.setOffRouteRecalculation(false);
        rerouted.setWrongDirectionRecalculation(false);
        rerouted.startGuidance();
        rerouted.updatePosition(progressFix(0.003, 0, 90));
        QCOMPARE(rerouted.stops(), QList<QPointF>({{0.006, 0}, {0.009, 0}}));
        QVERIFY(rerouted.m_calculationLifecycle.reroute.begin(false, true, true, false, false, false, rerouted.m_calculationLifecycle.scheduler));
        rerouted.m_calculationLifecycle.reroute.captureRequest(rerouted.m_progressSession.passed());
        auto replacement = rerouted.m_result.m_route;
        replacement.points = {{0.003, 0}, {0.006, 0}, {0.009, 0}, {0.012, 0}};
        replacement.stopIndices = {1, 2};
        rerouted.finishReroute(replacement);
        QCOMPARE(rerouted.stops(), QList<QPointF>({{0.006, 0}, {0.009, 0}}));
        rerouted.updatePosition(progressFix(0.006, 0, 90));
        QCOMPARE(rerouted.stops(), QList<QPointF>({{0.009, 0}}));
        rerouted.pauseGuidance();
        QCOMPARE(rerouted.stops(), QList<QPointF>({{0.009, 0}}));
        rerouted.startGuidance();
        QCOMPARE(rerouted.stops(), QList<QPointF>({{0.009, 0}}));
        rerouted.m_calculationLifecycle.reroute.resetRetry();
        QVERIFY(rerouted.m_calculationLifecycle.reroute.begin(false, true, true, false, false, false, rerouted.m_calculationLifecycle.scheduler));
        rerouted.m_calculationLifecycle.reroute.captureRequest(rerouted.m_progressSession.passed());
        replacement.points = {{0.006, 0}, {0.009, 0}, {0.012, 0}};
        replacement.stopIndices = {1};
        rerouted.finishReroute(replacement);
        rerouted.updatePosition(progressFix(0.009, 0, 90));
        QVERIFY(rerouted.stops().isEmpty());
    }
    RoutePlanner planner;
    planner.setSettings(navigationSettings);
    planner.m_result.m_route = route;
    planner.m_planning.targets.m_stops = {{0.003, 0}};
    planner.m_profileTransaction.m_router = QStringLiteral("pedestrian");
    planner.m_planning.targets.m_end = {0.003, 0.003};
    planner.m_planning.targets.m_destinationSet = true;
    planner.m_state = RoutePlanner::Ready;
    QSignalSpy speech(&planner, &RoutePlanner::speak);
    QSignalSpy stopped(&planner, &RoutePlanner::stopSpeaking);
    QSignalSpy intermediate(&planner, &RoutePlanner::intermediateArrived);
    planner.startGuidance();
    QStringList arrivalEvents;
    connect(&planner, &RoutePlanner::nextTargetChanged, &planner, [&] { arrivalEvents << QStringLiteral("target"); });
    connect(&planner, &RoutePlanner::stopsChanged, &planner, [&] { arrivalEvents << QStringLiteral("stops"); });
    connect(&planner, &RoutePlanner::intermediateArrived, &planner, [&] { arrivalEvents << QStringLiteral("intermediate"); });
    connect(&planner, &RoutePlanner::speak, &planner, [&](const QString &) { arrivalEvents << QStringLiteral("speech"); });
    planner.updatePosition(progressFix(0.003, 0.001, 0));
    QCOMPARE(arrivalEvents, QStringList({QStringLiteral("target"), QStringLiteral("target"),
                                        QStringLiteral("stops"), QStringLiteral("intermediate"),
                                        QStringLiteral("speech"), QStringLiteral("target")}));
    QCOMPARE(speech.count(), 1);
    QCOMPARE(speech.last().first().toString(), QStringLiteral("Intermediate destination reached."));
    QVERIFY(planner.guiding());
    QCOMPARE(intermediate.count(), 1);
    QVERIFY(planner.stops().isEmpty());
    QVERIFY(navigationSettings.value(QStringLiteral("navigation/activeRoute")).toMap()
                .value(QStringLiteral("stops")).toList().isEmpty());
    QCOMPARE(planner.nextTarget(), QGeoCoordinate(0.003, 0.003));
    {
        // Resume without an offline-map fixture, while preserving the saved stops.
        auto saved = navigationSettings.value(QStringLiteral("navigation/activeRoute")).toMap();
        saved.insert(QStringLiteral("profile"), RouteProvider::aircraftProfile);
        navigationSettings.setValue(QStringLiteral("navigation/activeRoute"), saved);
        RoutePlanner reopened;
        reopened.setSettings(navigationSettings);
        QVERIFY(reopened.resumePending());
        reopened.restoreNavigation(nullptr, progressFix(0.003, 0.001, 0));
        QTRY_VERIFY(reopened.guiding());
        QVERIFY(reopened.stops().isEmpty());
        QCOMPARE(reopened.nextTarget(), QGeoCoordinate(0.003, 0.003));
    }
    planner.updatePosition(progressFix(0.003, 0.0011, 0));
    QCOMPARE(intermediate.count(), 1);
    QCOMPARE(speech.count(), 1);
    planner.updatePosition(progressFix(0.003, 0.003, 0));
    QCOMPARE(speech.count(), 2);
    QCOMPARE(speech.last().first().toString(), QStringLiteral("You have arrived."));
    QVERIFY(!navigationSettings.contains(QStringLiteral("navigation/activeRoute")));
    QCOMPARE(stopped.count(), 2); // Start and destination; no stop after arrival speech.
    planner.updatePosition(progressFix(0.003, 0.00295, 0));
    QCOMPARE(speech.count(), 2);
    planner.finishArrival();
    QCOMPARE(speech.count(), 2);

    RoutePlanner muted;
    muted.m_result.m_route = route;
    muted.m_planning.targets.m_stops = {{0.003, 0}};
    muted.m_planning.targets.m_destinationSet = true;
    muted.m_state = RoutePlanner::Ready;
    muted.setVoiceMuted(true);
    QSignalSpy mutedSpeech(&muted, &RoutePlanner::speak);
    muted.startGuidance();
    muted.updatePosition(progressFix(0.003, 0.001, 0));
    muted.updatePosition(progressFix(0.003, 0.00295, 0));
    QCOMPARE(mutedSpeech.count(), 0);
    QVERIFY(!muted.guiding());

    RoutePlanner disabled;
    disabled.m_result.m_route = route;
    disabled.m_planning.targets.m_stops = {{0.003, 0}};
    disabled.m_planning.targets.m_destinationSet = true;
    disabled.m_state = RoutePlanner::Ready;
    disabled.setVoiceProvider(QStringLiteral("disabled"));
    QSignalSpy disabledSpeech(&disabled, &RoutePlanner::speak);
    disabled.startGuidance();
    disabled.updatePosition(progressFix(0.003, 0.001, 0));
    disabled.updatePosition(progressFix(0.003, 0.00295, 0));
    QCOMPARE(disabledSpeech.count(), 0);
    QVERIFY(disabled.arrivalPending());

    // Pausing or stopping during progress publication supersedes the outer
    // update, which must not republish its old navigation and guidance.
    for (const bool pause : {false, true}) {
        RoutePlanner reentrant;
        reentrant.m_result.m_route = route;
        reentrant.m_state = RoutePlanner::Ready;
        reentrant.setOffRouteRecalculation(false);
        reentrant.setWrongDirectionRecalculation(false);
        reentrant.setVoiceMuted(true);
        reentrant.startGuidance();
        reentrant.updatePosition(progressFix(0.001, 0, 90));
        QVERIFY(!reentrant.navigation().isEmpty());
        QStringList events;
        connect(&reentrant, &RoutePlanner::navigationChanged, &reentrant, [&] {
            events << (reentrant.navigation().isEmpty() ? QStringLiteral("empty") : QStringLiteral("populated"));
        });
        connect(&reentrant, &RoutePlanner::guidanceChanged, &reentrant, [&] { events << QStringLiteral("guidance"); });
        connect(&reentrant, &RoutePlanner::measuredRouteProgress, &reentrant, [&] {
            events << QStringLiteral("progress");
            if (pause)
                reentrant.pauseGuidance();
            else
                reentrant.stopGuidance();
        });
        reentrant.updatePosition(progressFix(0.0015, 0, 90));
        QCOMPARE(events, QStringList({QStringLiteral("progress"), QStringLiteral("empty"),
                                      QStringLiteral("guidance")}));
        QVERIFY(!reentrant.guiding());
        QCOMPARE(reentrant.guidancePaused(), pause);
        QVERIFY(reentrant.navigation().isEmpty());
        QCOMPARE(reentrant.guidance(), pause ? QStringLiteral("Navigation paused") : QString());
    }

    // finishReroute resets the live progress and advances the replacement
    // route inside the callback, before the original update resumes.
    {
        RoutePlanner reentrant;
        reentrant.m_result.m_route = route;
        reentrant.m_state = RoutePlanner::Ready;
        reentrant.setOffRouteRecalculation(false);
        reentrant.setWrongDirectionRecalculation(false);
        reentrant.setVoiceMuted(true);
        reentrant.startGuidance();
        reentrant.updatePosition(progressFix(0.001, 0, 90));
        QStringList events;
        bool nested = false;
        double outerRemaining = 0;
        QVariantMap nestedNavigation;
        auto replacement = route;
        replacement.steps[1].instruction = QStringLiteral("Replacement turn");
        replacement.points[2] = {0.003, 0.006};
        QStringList routeEvents;
        connect(&reentrant, &RoutePlanner::routeChanged, &reentrant, [&] { routeEvents << QStringLiteral("route"); });
        connect(&reentrant, &RoutePlanner::navigationChanged, &reentrant, [&] { events << QStringLiteral("navigation"); });
        connect(&reentrant, &RoutePlanner::measuredRouteProgress, &reentrant, [&] {
            events << QStringLiteral("progress");
            if (!nested) {
                nested = true;
                outerRemaining = reentrant.m_progressSession.latest().remaining;
                reentrant.finishReroute(replacement);
                nestedNavigation = reentrant.navigation();
            }
        });
        reentrant.updatePosition(progressFix(0.0015, 0, 90));
        QCOMPARE(events, QStringList({QStringLiteral("progress"), QStringLiteral("progress"),
                                      QStringLiteral("navigation")}));
        QCOMPARE(reentrant.navigation().value(QStringLiteral("instruction")).toString(),
                 QStringLiteral("Replacement turn"));
        QCOMPARE(routeEvents, QStringList({QStringLiteral("route")}));
        QVERIFY(reentrant.m_progressSession.latest().remaining > outerRemaining);
        QCOMPARE(reentrant.navigation(), nestedNavigation);
    }
}
