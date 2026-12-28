#include "MapViewTest.h"
#include "SpokenManeuverTest.h"
#include "mapview/routing/progress/StopProgressTestAccess.h"
#include "routing/announcements/RouteAnnouncements.h"
#include "routing/RoutePlanner.h"
#include "routing/RouteProgress.h"
#include "routing/RouteProvider.h"

#include <QDateTime>
#include <QGeoPositionInfo>
#include <QtTest>

#include <functional>
#include <limits>

struct MapViewTest::SpeechExamples {
    static void obsoleteRetry()
    {
        // An intermediate reached while the worker is running changes the targets.
        // Neither a successful nor a failed obsolete result owns the new request's
        // location-only retry delay.
        for (bool failed : {false, true}) {
            RoutePlanner stale;
            stale.setOffRouteRecalculation(false);
            stale.setWrongDirectionRecalculation(false);
            stale.m_result.m_route.points = {{0, 0}, {0, 0.02}};
            stale.m_state = RoutePlanner::Ready;
            stale.startGuidance();
            stale.m_progressSession.latestFix() = QGeoPositionInfo({0.005, 0}, QDateTime::currentDateTimeUtc());
            stale.m_calculationLifecycle.reroute.m_requestedStops = 0;
            StopProgressTestAccess::setPassed(stale.m_progressSession, 1);
            stale.m_calculationLifecycle.reroute.m_wait = 4500;
            stale.m_calculationLifecycle.reroute.m_finished.start();
            QSignalSpy errors(&stale, &RoutePlanner::rerouteFailed);
            auto result = stale.m_result.m_route;
            if (failed)
                result.error = QStringLiteral("obsolete error");
            stale.finishReroute(result);
            QCOMPARE(stale.m_calculationLifecycle.reroute.m_wait, 0);
            QVERIFY(!stale.m_calculationLifecycle.reroute.m_finished.isValid());
            QVERIFY(errors.isEmpty());
            stale.m_calculationLifecycle.reroute.m_requestedStops = stale.m_progressSession.passed();
            RouteProvider::Route currentFailure;
            currentFailure.error = QStringLiteral("current error");
            stale.finishReroute(currentFailure);
            QCOMPARE(stale.m_calculationLifecycle.reroute.m_wait, 3000);
            QVERIFY(stale.m_calculationLifecycle.reroute.m_finished.isValid());
            QCOMPARE(errors.size(), 1);
        }
    }

    static void repeatWindow()
    {
        // Forced repeat bypasses Android's long-prepare end window, even for cars.
        const double defaultSpeed = RouteProvider::profileSpeed(QStringLiteral("car"));
        const int longPrepare = int(defaultSpeed * 300);
        QCOMPARE(RouteAnnouncements::repeat(longPrepare, defaultSpeed, QStringLiteral("car")),
                 RouteAnnouncements::Prepare);
        QCOMPARE(RouteAnnouncements::repeat(longPrepare + 1, defaultSpeed, QStringLiteral("car")),
                 RouteAnnouncements::Continue);
        QCOMPARE(RouteAnnouncements::repeat(std::numeric_limits<double>::quiet_NaN(), defaultSpeed,
                                             QStringLiteral("car")), RouteAnnouncements::None);
    }

    static void followingStreet()
    {
        RoutePlanner planner;
        planner.m_result.m_route.steps = {
            {{0.001, 0}, QStringLiteral("Turn left"), 0, 1, QStringLiteral("TL")},
            {{0.002, 0}, QString(), 0, 2, QStringLiteral("TR")}
        };
        planner.m_result.m_route.steps[1].streetName = QStringLiteral("Main Street");
        RouteProgress::Update progress{};
        progress.spokenStep = 0;
        progress.spokenDistance = 1;
        progress.followingStep = 1;
        progress.followingDistance = 10;
        QGeoPositionInfo fix(QGeoCoordinate(0, 0), QDateTime::currentDateTimeUtc());
        fix.setAttribute(QGeoPositionInfo::GroundSpeed, 1);
        QSignalSpy speech(&planner, &RoutePlanner::speak);
        planner.setSpeakStreetNames(true);
        planner.announce(progress, fix);
        QCOMPARE(speech.size(), 1);
        QVERIFY(speech.takeFirst().first().toString().contains(QStringLiteral("Main Street")));
        planner.m_announcements.reset();
        planner.setSpeakStreetNames(false);
        planner.announce(progress, fix);
        QCOMPARE(speech.size(), 1);
        QVERIFY(!speech.takeFirst().first().toString().contains(QStringLiteral("Then in")));
    }

    static void emptyInstruction()
    {
        RoutePlanner emptyInstruction;
        emptyInstruction.m_result.m_route.steps = {{{0.001, 0}, QString(), 0, 1, QStringLiteral("TL")}};
        auto &step = emptyInstruction.m_result.m_route.steps[0];
        auto progress = RouteProgress::Update{};
        progress.spokenStep = 0;
        progress.spokenDistance = 1;
        QGeoPositionInfo fix(QGeoCoordinate(0, 0), QDateTime::currentDateTimeUtc());
        fix.setAttribute(QGeoPositionInfo::GroundSpeed, 1.0);
        QSignalSpy speech(&emptyInstruction, &RoutePlanner::speak);
        emptyInstruction.setSpeakStreetNames(true);
        emptyInstruction.setSpeakExitNumbers(false);
        step.streetName = QStringLiteral("Main Street");
        emptyInstruction.announce(progress, fix);
        QCOMPARE(speech.size(), 1);
        QVERIFY(speech.takeFirst().first().toString().contains(QStringLiteral("Main Street")));
        emptyInstruction.m_announcements.reset();
        emptyInstruction.setSpeakStreetNames(false);
        emptyInstruction.announce(progress, fix);
        QVERIFY(speech.isEmpty());
        emptyInstruction.m_announcements.reset();
        emptyInstruction.setSpeakExitNumbers(true);
        step.exitRef = QStringLiteral("24A");
        emptyInstruction.announce(progress, fix);
        QCOMPARE(speech.size(), 1);
        QVERIFY(speech.takeFirst().first().toString().contains(QStringLiteral("24 A")));
        emptyInstruction.m_announcements.reset();
        emptyInstruction.setSpeakExitNumbers(false);
        emptyInstruction.announce(progress, fix);
        QVERIFY(speech.isEmpty());
    }

    static void repeatTurnAround()
    {
        RoutePlanner repeatPlanner;
        const auto provider = QStringLiteral("recorded:en_0.voice.zip");
        repeatPlanner.setAvailableVoiceEngines({provider});
        repeatPlanner.setVoiceProvider(provider);
        repeatPlanner.m_calculationLifecycle.finishInitialization(false);
        repeatPlanner.m_progressSession.latestFix() = QGeoPositionInfo(QGeoCoordinate(0, 0), QDateTime::currentDateTimeUtc());
        repeatPlanner.m_turnAroundAnnounced = true;
        QSignalSpy recorded(&repeatPlanner, &RoutePlanner::speakCommands);
        QSignalSpy speech(&repeatPlanner, &RoutePlanner::speak);
        QVERIFY(recorded.isValid());
        QVERIFY(speech.isValid());
        repeatPlanner.repeatDirection();
        repeatPlanner.repeatDirection();
        QCOMPARE(recorded.size(), 2);
        QCOMPARE(recorded.first().at(0).toString(), QStringLiteral("Make a U-turn when possible."));
        QCOMPARE(recorded.first().at(1).toList().first().toMap().value(QStringLiteral("name")).toString(),
                 QStringLiteral("make_ut_wp"));
        QCOMPARE(recorded.last(), recorded.first());
        repeatPlanner.m_progressSession.latest().offRoute = true;
        repeatPlanner.repeatDirection();
        QCOMPARE(recorded.size(), 2);
        QCOMPARE(speech.size(), 0);
        repeatPlanner.m_progressSession.latest().offRoute = false;
        repeatPlanner.repeatDirection();
        QCOMPARE(recorded.size(), 3);
        repeatPlanner.setVoiceMuted(true);
        repeatPlanner.repeatDirection();
        QCOMPARE(recorded.size(), 3);
        repeatPlanner.setVoiceMuted(false);
        repeatPlanner.setVoiceProvider(QStringLiteral("disabled"));
        QVERIFY(!repeatPlanner.voiceMuted());
        QCOMPARE(repeatPlanner.voiceProvider(), QStringLiteral("disabled"));
        QVERIFY(repeatPlanner.m_calculationLifecycle.live().guiding());
        QVERIFY(repeatPlanner.m_progressSession.latestFix().isValid());
        QVERIFY(repeatPlanner.m_turnAroundAnnounced);
        QCOMPARE(speech.size(), 0);
        repeatPlanner.repeatDirection();
        QCOMPARE(recorded.size(), 3);
        QCOMPARE(speech.size(), 0);
    }

    static void repeatWhileOffRoute()
    {
        RoutePlanner repeatPlanner;
        const auto provider = QStringLiteral("recorded:en_0.voice.zip");
        repeatPlanner.setAvailableVoiceEngines({provider});
        repeatPlanner.setVoiceProvider(provider);
        repeatPlanner.m_calculationLifecycle.finishInitialization(false);
        repeatPlanner.m_progressSession.latestFix() = QGeoPositionInfo(QGeoCoordinate(0, 0), QDateTime::currentDateTimeUtc());
        repeatPlanner.m_progressSession.latestFix().setAttribute(QGeoPositionInfo::GroundSpeed, 35.0);
        repeatPlanner.m_result.m_route.steps = {
            {QPointF(0.004, 0), QStringLiteral("Turn left"), 0, 1, QStringLiteral("TL")}
        };
        repeatPlanner.m_progressSession.latest().spokenStep = 0;
        repeatPlanner.m_progressSession.latest().spokenDistance = 400;

        QSignalSpy recorded(&repeatPlanner, &RoutePlanner::speakCommands);
        QSignalSpy speech(&repeatPlanner, &RoutePlanner::speak);
        repeatPlanner.m_progressSession.latest().offRoute = true;
        repeatPlanner.repeatDirection();
        QCOMPARE(recorded.size(), 0);
        QCOMPARE(speech.size(), 0);
        repeatPlanner.m_progressSession.latest().offRoute = false;
        repeatPlanner.repeatDirection();
        QCOMPARE(recorded.size(), 1);
        const auto firstRepeat = recorded.first();
        repeatPlanner.repeatDirection();
        QCOMPARE(recorded.size(), 2);
        QCOMPARE(recorded.last(), firstRepeat);
        QVERIFY(speech.isEmpty());
        recorded.removeLast();
        auto command = recorded.takeFirst().at(1).toList().first().toMap();
        QCOMPARE(command.value(QStringLiteral("name")).toString(), QStringLiteral("prepare_turn"));

        repeatPlanner.announce(repeatPlanner.m_progressSession.latest(), repeatPlanner.m_progressSession.latestFix());
        QCOMPARE(recorded.size(), 1);
        command = recorded.first().at(1).toList().first().toMap();
        QCOMPARE(command.value(QStringLiteral("name")).toString(), QStringLiteral("turn"));
    }

    static void intermediateDistance(double followingMetres)
    {
        RoutePlanner targetPlanner;
        const bool near = followingMetres <= 224.4;
        const double stopX = 0.00009 + followingMetres / 111319.49;
        targetPlanner.m_result.m_route.points = {{0, 0}, {0.00009, 0}, {stopX, 0}, {stopX + 0.002, 0}};
        targetPlanner.m_result.m_route.steps = {
            {targetPlanner.m_result.m_route.points.at(1), QStringLiteral("Turn left"), 0, 1, QStringLiteral("TL")},
            {targetPlanner.m_result.m_route.points.at(3), QStringLiteral("Turn right"), 0, 3, QStringLiteral("TR")}
        };
        targetPlanner.m_result.m_route.steps[0].streetName = QStringLiteral("Straße");
        targetPlanner.m_result.m_route.stopIndices = {2};
        targetPlanner.m_progressSession.matcher().reset(targetPlanner.m_result.m_route, {targetPlanner.m_result.m_route.points.at(2)});
        const auto provider = QStringLiteral("recorded:en_0.voice.zip");
        targetPlanner.setAvailableVoiceEngines({provider});
        targetPlanner.setVoiceProvider(provider);
        QGeoPositionInfo targetFix(QGeoCoordinate(0, 0), QDateTime::currentDateTimeUtc());
        targetFix.setAttribute(QGeoPositionInfo::GroundSpeed, 12.5);
        const auto targetProgress = targetPlanner.m_progressSession.matcher().advance(targetFix, targetPlanner.m_result.m_route, 12);
        QVERIFY(targetPlanner.m_progressSession.matcher().guidanceDirections().has_value());
        const auto &guidance = *targetPlanner.m_progressSession.matcher().guidanceDirections();
        QCOMPARE(targetProgress.guidanceStep, 0);
        QCOMPARE(targetProgress.guidanceFollowingStep, guidance.stopDirections.first());
        QCOMPARE(guidance.directions.at(targetProgress.guidanceStep).turn, QStringLiteral("TL"));
        QCOMPARE(guidance.directions.at(targetProgress.guidanceFollowingStep).turn, QStringLiteral("C"));
        QVERIFY(targetProgress.guidanceDistance > 0 && targetProgress.guidanceDistance < 12);
        QVERIFY(qAbs(targetProgress.guidanceFollowingDistance - followingMetres) < 1);
        QSignalSpy recorded(&targetPlanner, &RoutePlanner::speakCommands);
        QSignalSpy speech(&targetPlanner, &RoutePlanner::speak);
        std::function<QString(const QString &)> capturedRenderer;
        connect(&targetPlanner, &RoutePlanner::speakCommands, &targetPlanner,
                [&] { capturedRenderer = targetPlanner.maneuverRenderer(); });
        targetPlanner.announce(targetProgress, targetFix);
        QVERIFY(capturedRenderer);
        const auto originalMessage = capturedRenderer(QStringLiteral("en_US"));
        QVERIFY(!originalMessage.isEmpty());
        const auto germanMessage = capturedRenderer(QStringLiteral("de_DE"));
        QVERIFY(originalMessage.contains(QStringLiteral("Strasse")));
        QVERIFY(germanMessage.contains(QStringLiteral("Straße")));
        targetPlanner.m_result.m_route.steps.clear();
        QCOMPARE(capturedRenderer(QStringLiteral("en_US")), originalMessage);
        QCOMPARE(capturedRenderer(QStringLiteral("de_DE")), germanMessage);
        QVERIFY(!targetPlanner.maneuverRenderer());
        QVariantList commands;
        for (const auto &event : recorded)
            commands.append(event.at(1).toList());
        QStringList names;
        for (const auto &command : commands)
            names.append(command.toMap().value(QStringLiteral("name")).toString());
        if (near) {
            QCOMPARE(names, (QStringList{QStringLiteral("turn"), QStringLiteral("then"),
                                         QStringLiteral("go_ahead"), QStringLiteral("and_arrive_intermediate")}));
            const auto args = commands.at(2).toMap().value(QStringLiteral("args")).toList();
            QVERIFY(!args.isEmpty());
            QVERIFY(qAbs(args.first().toDouble() - targetProgress.guidanceFollowingDistance) < 0.01);
        } else {
            QCOMPARE(names, QStringList{QStringLiteral("turn")});
        }
        QVERIFY(speech.isEmpty());
    }

    static void recordedArrival(RoutePlanner &associatedPlanner, RouteProgress::Update &associatedProgress,
                                QGeoPositionInfo &atStart, QSignalSpy &associatedSpeech, QSignalSpy &associatedCommands)
    {
        associatedSpeech.clear();
        associatedPlanner.m_announcements.reset();
        associatedPlanner.announce(associatedProgress, atStart);
        QCOMPARE(associatedSpeech.size(), 0);
        QCOMPARE(associatedCommands.size(), 1);
        const auto recorded = associatedCommands.takeFirst();
        QVERIFY(recorded.at(0).toString().contains(QStringLiteral("intermediate destination")));
        const auto commands = recorded.at(1).toList();
        QCOMPARE(commands.size(), 2);
        const auto goAhead = commands.at(0).toMap();
        QCOMPARE(goAhead.value(QStringLiteral("name")).toString(), QStringLiteral("go_ahead"));
        const auto goAheadArgs = goAhead.value(QStringLiteral("args")).toList();
        QCOMPARE(goAheadArgs.size(), 2);
        QCOMPARE(goAheadArgs.at(0).toDouble(), associatedProgress.guidanceDistance);
        QCOMPARE(goAheadArgs.at(1).toMap(), QVariantMap{});
        const auto arrival = commands.at(1).toMap();
        QCOMPARE(arrival.value(QStringLiteral("name")).toString(), QStringLiteral("and_arrive_intermediate"));
        const auto arrivalArgs = arrival.value(QStringLiteral("args")).toList();
        QCOMPARE(arrivalArgs.size(), 1);
        QCOMPARE(arrivalArgs.first().toString(), QString());
    }

    static void arrivalWindows(RoutePlanner &associatedPlanner, RouteProgress::Update &associatedProgress,
                               QGeoPositionInfo &atStart, QSignalSpy &associatedSpeech, QSignalSpy &associatedCommands,
                               const QString &provider)
    {
        auto prepareProgress = associatedProgress;
        // The car prepare window is 1125–1437 m at the default speed.
        prepareProgress.guidanceDistance = 1250;
        prepareProgress.guidanceFollowingStep = -1;
        auto closeFollowing = associatedProgress;
        const auto &directions = associatedPlanner.m_progressSession.matcher().guidanceDirections()->directions;
        QCOMPARE(directions.last().turn, QStringLiteral("TL"));
        closeFollowing.guidanceFollowingStep = directions.size() - 1;
        closeFollowing.guidanceFollowingDistance = 1;
        const auto commandNames = [&associatedCommands] {
            QStringList names;
            for (const auto &command : associatedCommands.takeFirst().at(1).toList())
                names.append(command.toMap().value(QStringLiteral("name")).toString());
            return names;
        };
        associatedPlanner.m_announcements.reset();
        associatedPlanner.announce(prepareProgress, atStart);
        QCOMPARE(associatedCommands.size(), 1);
        QCOMPARE(commandNames(), (QStringList{QStringLiteral("go_ahead"), QStringLiteral("and_arrive_intermediate")}));
        associatedPlanner.announce(closeFollowing, atStart);
        QCOMPARE(associatedCommands.size(), 1);
        QCOMPARE(commandNames(), (QStringList{QStringLiteral("go_ahead"), QStringLiteral("then"), QStringLiteral("bear_left")}));
        associatedPlanner.announce(closeFollowing, atStart, true);
        QCOMPARE(associatedCommands.size(), 1);
        QCOMPARE(commandNames(), (QStringList{QStringLiteral("go_ahead"), QStringLiteral("then"),
                                             QStringLiteral("bear_left"), QStringLiteral("and_arrive_intermediate")}));
        QVERIFY(associatedSpeech.isEmpty());

        associatedPlanner.setVoiceProvider(QStringLiteral("auto"));
        associatedPlanner.m_announcements.reset();
        associatedPlanner.announce(prepareProgress, atStart);
        QCOMPARE(associatedSpeech.size(), 1);
        QVERIFY(associatedSpeech.takeFirst().first().toString().contains(QStringLiteral("intermediate destination")));
        associatedPlanner.announce(associatedProgress, atStart);
        QVERIFY(associatedSpeech.isEmpty());

        // Arrival prompts remain enabled when turn-by-turn directions are off.
        associatedPlanner.setTurnByTurnDirections(false);
        associatedPlanner.m_announcements.reset();
        associatedPlanner.announce(associatedProgress, atStart);
        QCOMPARE(associatedSpeech.size(), 1);
        QVERIFY(associatedSpeech.takeFirst().first().toString().contains(QStringLiteral("intermediate destination")));
        associatedPlanner.announce(associatedProgress, atStart);
        QVERIFY(associatedSpeech.isEmpty());
        associatedPlanner.announce(associatedProgress, atStart, true);
        QCOMPARE(associatedSpeech.size(), 1);
        associatedSpeech.clear();
        associatedPlanner.setVoiceProvider(provider);
        associatedPlanner.m_announcements.reset();
        associatedPlanner.announce(associatedProgress, atStart);
        QCOMPARE(associatedCommands.size(), 1);
        QCOMPARE(commandNames(), (QStringList{QStringLiteral("go_ahead"), QStringLiteral("and_arrive_intermediate")}));
        associatedPlanner.setVoiceMuted(true);
        associatedPlanner.m_announcements.reset();
        associatedPlanner.announce(associatedProgress, atStart);
        QVERIFY(associatedCommands.isEmpty());
        associatedPlanner.setVoiceMuted(false);
        associatedPlanner.setTurnByTurnDirections(true);
        associatedPlanner.setVoiceProvider(QStringLiteral("auto"));
    }

    static void arrivalWithoutDirections(QGeoPositionInfo &atStart)
    {
        RoutePlanner turnArrival;
        turnArrival.m_result.m_route.steps = {{{0.002, 0}, QStringLiteral("Turn left"), 0, 1, QStringLiteral("TL")}};
        RouteProgress::Update turnAtStop;
        turnAtStop.spokenStep = 0;
        turnAtStop.spokenDistance = 250;
        turnAtStop.guidanceIntermediate = true;
        turnArrival.setTurnByTurnDirections(false);
        QSignalSpy turnSpeech(&turnArrival, &RoutePlanner::speak);
        turnArrival.announce(turnAtStop, atStart);
        QCOMPARE(turnSpeech.size(), 1);
        const auto arrivalText = turnSpeech.takeFirst().first().toString();
        QVERIFY(arrivalText.contains(QStringLiteral("intermediate destination")));
        QVERIFY(!arrivalText.contains(QStringLiteral("Turn left")));
        turnArrival.announce(turnAtStop, atStart);
        QVERIFY(turnSpeech.isEmpty());
    }

    static void setUpAssociatedStop(RoutePlanner &associatedPlanner)
    {
        // A 222 m intermediate is inside the car approach window but beyond
        // its suppressed approach-end distance.
        associatedPlanner.m_result.m_route.points = {{0, 0}, {0.002, 0}, {0.003, 0}, {0.004, 0}};
        associatedPlanner.m_result.m_route.steps = {
            {{0.004, 0}, QStringLiteral("Turn left"), 444, 3, QStringLiteral("TL")}
        };
        associatedPlanner.m_result.m_route.stopIndices = {1};
        associatedPlanner.m_progressSession.matcher().reset(associatedPlanner.m_result.m_route, {{0.002, 0}});
    }

    static void checkRemainingStopAfterReroute(RoutePlanner &associatedPlanner)
    {
        // A reroute contains only unpassed stops, while the planner retains the
        // complete stop list. The old stop must not enter the association.
        associatedPlanner.m_planning.targets.m_stops = {{-0.01, 0}, {0.002, 0}};
        StopProgressTestAccess::setPassed(associatedPlanner.m_progressSession, 1);
        associatedPlanner.m_calculationLifecycle.reroute.m_requestedStops = 1;
        const auto rerouted = associatedPlanner.m_result.m_route;
        associatedPlanner.finishReroute(rerouted);
        QCOMPARE(StopProgressTestAccess::routeBase(associatedPlanner.m_progressSession), 1);
        QVERIFY(associatedPlanner.m_progressSession.matcher().guidanceDirections().has_value());
        QCOMPARE(associatedPlanner.m_progressSession.matcher().guidanceDirections()->stopDirections.size(), 1);
        const auto &associated = *associatedPlanner.m_progressSession.matcher().guidanceDirections();
        QCOMPARE(associated.directions.at(associated.stopDirections.first()).pointIndex, 1);
        QCOMPARE(associated.directions.at(associated.stopDirections.first()).turn, QStringLiteral("C"));
    }

    static void associatedStop()
    {
        RoutePlanner associatedPlanner;
        setUpAssociatedStop(associatedPlanner);
        QGeoPositionInfo atStart(QGeoCoordinate(0, 0), QDateTime::currentDateTimeUtc());
        atStart.setAttribute(QGeoPositionInfo::GroundSpeed, 12.5);
        auto associatedProgress = associatedPlanner.m_progressSession.matcher().advance(atStart, associatedPlanner.m_result.m_route, 12);
        QCOMPARE(associatedProgress.immediateStep, 0);
        QCOMPARE(associatedProgress.spokenStep, 0);
        QCOMPARE(associatedProgress.guidanceStep, 0);
        QVERIFY(associatedProgress.guidanceIntermediate);
        QSignalSpy associatedSpeech(&associatedPlanner, &RoutePlanner::speak);
        associatedPlanner.announce(associatedProgress, atStart);
        QCOMPARE(associatedSpeech.size(), 1);
        QVERIFY(associatedSpeech.first().first().toString().contains(QStringLiteral("intermediate destination")));
        QCOMPARE(associatedPlanner.m_result.m_route.steps.first().turn, QStringLiteral("TL"));

        // The associated straight intermediate must reach the recorded player
        // as a distance followed by an intermediate-arrival command.
        const auto provider = QStringLiteral("recorded:en_0.voice.zip");
        associatedPlanner.setAvailableVoiceEngines({provider});
        associatedPlanner.setVoiceProvider(provider);
        QCOMPARE(associatedPlanner.voiceProvider(), provider);
        QSignalSpy associatedCommands(&associatedPlanner, &RoutePlanner::speakCommands);
        SpeechExamples::recordedArrival(associatedPlanner, associatedProgress, atStart, associatedSpeech, associatedCommands);
        if (QTest::currentTestFailed()) return;
        SpeechExamples::arrivalWindows(associatedPlanner, associatedProgress, atStart, associatedSpeech, associatedCommands, provider);
        if (QTest::currentTestFailed()) return;
        SpeechExamples::arrivalWithoutDirections(atStart);
        if (QTest::currentTestFailed()) return;
        checkRemainingStopAfterReroute(associatedPlanner);
        if (QTest::currentTestFailed())
            return;

        // A mismatched route/stop count must not suppress or reindex normal speech.
        associatedPlanner.m_progressSession.matcher().reset(associatedPlanner.m_result.m_route, {{0.002, 0}, {0.003, 0}});
        QVERIFY(!associatedPlanner.m_progressSession.matcher().guidanceDirections());
        QGeoPositionInfo afterStop(QGeoCoordinate(0, 0.002), atStart.timestamp());
        afterStop.setAttribute(QGeoPositionInfo::GroundSpeed, 12.5);
        const auto fallback = associatedPlanner.m_progressSession.matcher().advance(afterStop, associatedPlanner.m_result.m_route, 12);
        QCOMPARE(fallback.guidanceStep, -1);
        QCOMPARE(fallback.immediateStep, 0);
        associatedPlanner.m_announcements.reset();
        associatedSpeech.clear();
        associatedPlanner.announce(fallback, afterStop);
        QCOMPARE(associatedSpeech.size(), 1);
        QVERIFY(associatedSpeech.first().first().toString().contains(QStringLiteral("Turn left")));
    }

    static void walkingTiming(RoutePlanner &planner)
    {
        planner.setProfile(QStringLiteral("pedestrian"));
        planner.setArrivalDistance(RoutePlanner::ArrivalLate);
        auto turnProgress = RouteProgress::Update{};
        turnProgress.spokenStep = 0;
        turnProgress.spokenDistance = 10;
        planner.m_result.m_route.steps = {{{0.003, 0}, QStringLiteral("Turn left"), 333, 1, QStringLiteral("TL")}};
        QSignalSpy timingSpeech(&planner, &RoutePlanner::speak);
        QGeoPositionInfo walkingFix(QGeoCoordinate(0, 0), QDateTime::currentDateTimeUtc());
        walkingFix.setAttribute(QGeoPositionInfo::GroundSpeed, 1.11);
        planner.announce(turnProgress, walkingFix);
        QVERIFY(timingSpeech.isEmpty());
        planner.m_deviationAnnouncements.m_repeatAfter = 60000;
        turnProgress.spokenDistance = 6;
        planner.announce(turnProgress, walkingFix);
        QCOMPARE(timingSpeech.size(), 1);
        QCOMPARE(planner.m_deviationAnnouncements.m_repeatAfter, 0);
        planner.m_deviationAnnouncements.m_repeatAfter = 60000;
        planner.announce(turnProgress, walkingFix);
        QCOMPARE(planner.m_deviationAnnouncements.m_repeatAfter, 60000);
        planner.m_announcements.reset();
        planner.setVoiceMuted(true);
        planner.announce(turnProgress, walkingFix);
        QCOMPARE(planner.m_deviationAnnouncements.m_repeatAfter, 0);
        QCOMPARE(timingSpeech.size(), 1);
        planner.setVoiceMuted(false);
        planner.m_deviationAnnouncements.m_repeatAfter = 60000;
        planner.announce(turnProgress, walkingFix, true);
        QCOMPARE(planner.m_deviationAnnouncements.m_repeatAfter, 0);
        planner.m_deviationAnnouncements.m_repeatAfter = 60000;
        turnProgress.spokenDistance = 1000;
        planner.announce(turnProgress, walkingFix, true);
        QCOMPARE(planner.m_deviationAnnouncements.m_repeatAfter, 60000);
    }

    static void spokenStreet(RoutePlanner &planner, RouteProgress::Update &progress, QGeoPositionInfo &fix,
                             QSignalSpy &speech)
    {
        QCOMPARE(progress.spokenStep, 0);
        planner.announce(progress, fix);
        QCOMPARE(speech.count(), 1);
        const auto spoken = speech.takeFirst().first().toString();
        QVERIFY(spoken.contains(QStringLiteral("Turn left")));
        QVERIFY(spoken.contains(QStringLiteral("A12")));
        QVERIFY(spoken.contains(QStringLiteral("Main Street")));
        QVERIFY(spoken.contains(QStringLiteral("24 A")));

        planner.m_announcements.reset();
        planner.setSpeakStreetNames(false);
        planner.setSpeakExitNumbers(false);
        planner.announce(progress, fix);
        QCOMPARE(speech.count(), 1);
        const auto withoutStreet = speech.takeFirst().first().toString();
        QVERIFY(withoutStreet.contains(QStringLiteral("Turn left")));
        QVERIFY(!withoutStreet.contains(QStringLiteral("Main Street")));
        QVERIFY(!withoutStreet.contains(QStringLiteral("A12")));
        QVERIFY(!withoutStreet.contains(QStringLiteral("24 A")));
    }

    static void recordedExit(RoutePlanner &planner, RouteProgress::Update &progress, QGeoPositionInfo &fix,
                             QSignalSpy &recorded)
    {
        planner.m_announcements.reset();
        planner.announce(progress, fix);
        QCOMPARE(recorded.size(), 1);
        const auto commands = recorded.first().at(1).toList();
        QCOMPARE(commands.size(), 1);
        const auto args = commands.first().toMap().value(QStringLiteral("args")).toList();
        QCOMPARE(args.first().toString(), QStringLiteral("left"));
        QVERIFY(args.at(1).toDouble() > 0);
        planner.setSpeakExitNumbers(true);
        planner.m_result.m_route.steps[0].exitRef = QStringLiteral("12");
        planner.m_announcements.reset();
        recorded.clear();
        planner.announce(progress, fix);
        QCOMPARE(recorded.size(), 1);
        const auto exitCommand = recorded.first().at(1).toList().first().toMap();
        QCOMPARE(exitCommand.value(QStringLiteral("name")).toString(), QStringLiteral("take_exit"));
        const auto exitArgs = exitCommand.value(QStringLiteral("args")).toList();
        QCOMPARE(exitArgs.at(0).toString(), QStringLiteral("left"));
        QCOMPARE(exitArgs.at(2).toString(), QStringLiteral("12"));
        QCOMPARE(exitArgs.at(3).toInt(), 12);
    }

    static void continueToExit(RoutePlanner &planner, QGeoPositionInfo &fix, QSignalSpy &recorded,
                               RouteProgress::Update &farProgress)
    {
        farProgress.spokenDistance = 4000;
        planner.m_announcements.reset();
        recorded.clear();
        planner.announce(farProgress, fix);
        farProgress.spokenDistance = 3800;
        planner.announce(farProgress, fix);
        QCOMPARE(recorded.size(), 1);
        const auto continueCommands = recorded.takeFirst().at(1).toList();
        QCOMPARE(continueCommands.size(), 3);
        QCOMPARE(continueCommands.at(0).toMap().value(QStringLiteral("name")).toString(), QStringLiteral("go_ahead"));
        QCOMPARE(continueCommands.at(1).toMap().value(QStringLiteral("name")).toString(), QStringLiteral("then"));
        QCOMPARE(continueCommands.at(2).toMap().value(QStringLiteral("name")).toString(), QStringLiteral("take_exit"));
        planner.setSpeakExitNumbers(false);
        planner.setSpeakStreetNames(true);
        planner.m_announcements.reset();
        farProgress.spokenDistance = 4000;
        planner.announce(farProgress, fix);
        farProgress.spokenDistance = 3800;
        planner.announce(farProgress, fix);
        QCOMPARE(recorded.size(), 1);
        const auto namedContinue = recorded.takeFirst();
        QVERIFY(namedContinue.at(0).toString().contains(QStringLiteral("Main Street")));
        const auto namedCommand = namedContinue.at(1).toList().first().toMap();
        QCOMPARE(namedCommand.value(QStringLiteral("name")).toString(), QStringLiteral("go_ahead"));
        const auto namedArgs = namedCommand.value(QStringLiteral("args")).toList();
        QCOMPARE(namedArgs.size(), 2);
        QCOMPARE(namedArgs.at(1).typeId(), QMetaType::QVariantMap);
        QVERIFY(namedArgs.at(1).toMap().isEmpty());
        planner.setSpeakStreetNames(false);
        planner.m_announcements.reset();
        farProgress.spokenDistance = 4000;
        planner.announce(farProgress, fix);
        farProgress.spokenDistance = 3800;
        planner.announce(farProgress, fix);
        QCOMPARE(recorded.size(), 1);
        const auto unnamedContinue = recorded.takeFirst();
        QVERIFY(!unnamedContinue.at(0).toString().contains(QStringLiteral("Main Street")));
        const auto unnamedCommand = unnamedContinue.at(1).toList().first().toMap();
        QCOMPARE(unnamedCommand.value(QStringLiteral("name")).toString(), QStringLiteral("go_ahead"));
        const auto unnamedArgs = unnamedCommand.value(QStringLiteral("args")).toList();
        QCOMPARE(unnamedArgs.size(), 2);
        QCOMPARE(unnamedArgs.at(1).typeId(), QMetaType::QVariantMap);
        QVERIFY(unnamedArgs.at(1).toMap().isEmpty());
    }

    static void alphanumericFallback(RoutePlanner &planner, RouteProgress::Update &progress, QGeoPositionInfo &fix,
                                     QSignalSpy &speech, QSignalSpy &recorded, RouteProgress::Update &farProgress)
    {
        planner.setSpeakExitNumbers(true);
        planner.m_result.m_route.steps[0].exitRef = QStringLiteral("24A");
        planner.m_announcements.reset();
        recorded.clear();
        farProgress.spokenDistance = 4000;
        planner.announce(farProgress, fix);
        farProgress.spokenDistance = 3800;
        planner.announce(farProgress, fix);
        QVERIFY(recorded.isEmpty());
        const auto fallback = speech.takeFirst().first().toString();
        QVERIFY(fallback.contains(QStringLiteral("Continue")));
        QVERIFY(fallback.contains(QStringLiteral("24 A")));
        planner.m_announcements.reset();
        recorded.clear();
        planner.announce(progress, fix);
        QVERIFY(recorded.isEmpty());
        QVERIFY(speech.takeFirst().first().toString().contains(QStringLiteral("24 A")));
        planner.m_result.m_route.steps[0].exitRef = QStringLiteral("12A-3:B4C");
        planner.m_announcements.reset();
        planner.announce(progress, fix);
        QVERIFY(recorded.isEmpty());
        QVERIFY(speech.takeFirst().first().toString().contains(QStringLiteral("12 A 3 B4 C")));
        QCOMPARE(planner.m_result.m_route.steps[0].exitRef, QStringLiteral("12A-3:B4C"));
        planner.setSpeakExitNumbers(false);
        planner.m_announcements.reset();
        planner.announce(progress, fix);
        QCOMPARE(recorded.size(), 1);
        QVERIFY(!recorded.takeFirst().at(0).toString().contains(QStringLiteral("exit")));
        planner.setSpeakExitNumbers(true);
        planner.setVoiceProvider(QStringLiteral("auto"));
    }

    static void periodicReminder(RoutePlanner &planner, RouteProgress::Update &progress, QGeoPositionInfo &fix,
                                 QSignalSpy &speech)
    {
        planner.m_announcements.reset();
        planner.setSpeakStreetNames(true);
        planner.setVoiceMuted(true);
        planner.announce(progress, fix);
        QCOMPARE(speech.count(), 0);
        planner.setVoiceMuted(false);
        planner.setVoiceProvider(QStringLiteral("disabled"));
        planner.m_announcements.reset();
        planner.announce(progress, fix);
        QCOMPARE(speech.count(), 0);
        planner.setVoiceProvider(QStringLiteral("auto"));
        planner.setTurnByTurnDirections(false);
        planner.m_announcements.reset();
        planner.announce(progress, fix);
        QCOMPARE(speech.count(), 0);
        planner.setKeepInforming(1);
        planner.m_result.m_route.steps[0].exitRef.clear();
        planner.m_lastSpokenAt = QDateTime::currentMSecsSinceEpoch() - 61'000;
        auto invalidDistance = progress;
        for (double value : {0.0, -1.0, std::numeric_limits<double>::quiet_NaN()}) {
            invalidDistance.spokenDistance = value;
            planner.announce(invalidDistance, fix);
            QCOMPARE(speech.count(), 0);
        }
        const auto expiredReminder = planner.m_lastSpokenAt;
        QVERIFY(expiredReminder.has_value());
        planner.setVoiceMuted(true);
        planner.announce(progress, fix);
        QCOMPARE(speech.count(), 0);
        QCOMPARE(planner.m_lastSpokenAt, expiredReminder);
        planner.setVoiceMuted(false);
        planner.setVoiceProvider(QStringLiteral("disabled"));
        planner.announce(progress, fix);
        QCOMPARE(speech.count(), 0);
        QCOMPARE(planner.m_lastSpokenAt, expiredReminder);
        planner.setVoiceProvider(QStringLiteral("auto"));
        planner.announce(progress, fix);
        QCOMPARE(speech.count(), 1);
        const auto periodicStreet = speech.takeFirst().first().toString();
        QVERIFY(periodicStreet.startsWith(QStringLiteral("Continue for")));
        QVERIFY(periodicStreet.contains(QStringLiteral("A12")));
        QVERIFY(periodicStreet.contains(QStringLiteral("Main Street")));
        planner.announce(progress, fix);
        QCOMPARE(speech.count(), 0);
        planner.setSpeakStreetNames(false);
        planner.m_lastSpokenAt = QDateTime::currentMSecsSinceEpoch() - 61'000;
        planner.announce(progress, fix);
        QCOMPARE(speech.size(), 1);
        const auto periodicWithoutStreet = speech.takeFirst().first().toString();
        QVERIFY(!periodicWithoutStreet.contains(QStringLiteral("Main Street")));
        QVERIFY(!periodicWithoutStreet.contains(QStringLiteral("A12")));
        planner.setSpeakStreetNames(true);
    }

    static void currentRoadAndExit(RoutePlanner &planner, RouteProgress::Update &progress, QGeoPositionInfo &fix,
                                   QSignalSpy &speech, QSignalSpy &recorded)
    {
        const auto originalStep = planner.m_result.m_route.steps[0];
        planner.m_result.m_route.steps[0].streetRef.clear();
        planner.m_result.m_route.steps[0].streetName.clear();
        planner.m_result.m_route.roads = {{{1, {}, QStringLiteral("Current Road")}, 0, 1, 0, QStringLiteral("R12")}};
        auto currentRoadProgress = progress;
        currentRoadProgress.matchedEdge = 0;
        planner.m_lastSpokenAt = QDateTime::currentMSecsSinceEpoch() - 61'000;
        planner.announce(currentRoadProgress, fix);
        QCOMPARE(speech.size(), 1);
        const auto currentRoad = speech.takeFirst().first().toString();
        QVERIFY(currentRoad.contains(QStringLiteral("R12")));
        QVERIFY(currentRoad.contains(QStringLiteral("Current Road")));
        planner.m_result.m_route.roads[0].road.name.clear();
        planner.m_lastSpokenAt = QDateTime::currentMSecsSinceEpoch() - 61'000;
        planner.announce(currentRoadProgress, fix);
        QCOMPARE(speech.size(), 1);
        QVERIFY(speech.takeFirst().first().toString().contains(QStringLiteral("on R12")));
        currentRoadProgress.matchedEdge = 1;
        planner.m_lastSpokenAt = QDateTime::currentMSecsSinceEpoch() - 61'000;
        planner.announce(currentRoadProgress, fix);
        QCOMPARE(speech.size(), 1);
        QVERIFY(!speech.takeFirst().first().toString().contains(QStringLiteral("Current Road")));
        planner.m_result.m_route.steps[0] = originalStep;
        planner.m_result.m_route.roads.clear();
        planner.setTurnByTurnDirections(true);
        planner.setSpeakExitNumbers(true);
        planner.m_result.m_route.steps[0].exitRef = QStringLiteral("12");
        planner.setVoiceProvider(QStringLiteral("recorded:en_0.voice.zip"));
        planner.m_lastSpokenAt = QDateTime::currentMSecsSinceEpoch() - 61'000;
        recorded.clear();
        planner.announce(progress, fix);
        QCOMPARE(recorded.size(), 1);
        QVERIFY(recorded.first().at(0).toString().contains(QStringLiteral("Main Street")));
        const auto periodicCommands = recorded.takeFirst().at(1).toList();
        QCOMPARE(periodicCommands.size(), 3);
        QCOMPARE(periodicCommands.at(0).toMap().value(QStringLiteral("name")).toString(), QStringLiteral("go_ahead"));
        QCOMPARE(periodicCommands.at(1).toMap().value(QStringLiteral("name")).toString(), QStringLiteral("then"));
        QCOMPARE(periodicCommands.at(2).toMap().value(QStringLiteral("name")).toString(), QStringLiteral("take_exit"));
        planner.m_result.m_route.steps[0].exitRef = QStringLiteral("24A");
        planner.m_lastSpokenAt = QDateTime::currentMSecsSinceEpoch() - 61'000;
        planner.announce(progress, fix);
        QVERIFY(recorded.isEmpty());
        QCOMPARE(speech.size(), 1);
        QVERIFY(speech.takeFirst().first().toString().contains(QStringLiteral("24 A")));
        planner.setKeepInforming(0);
    }

    static void followingTurn(RoutePlanner &planner, QGeoPositionInfo &fix, QSignalSpy &recorded,
                              RouteProgress::Update &straight)
    {
        planner.m_announcements.reset();
        recorded.clear();
        planner.announce(straight, fix);
        QCOMPARE(recorded.size(), 1);
        const auto straightCommands = recorded.takeFirst().at(1).toList();
        QCOMPARE(straightCommands.size(), 3);
        QCOMPARE(straightCommands.at(0).toMap().value(QStringLiteral("name")).toString(), QStringLiteral("go_ahead"));
        QCOMPARE(straightCommands.at(1).toMap().value(QStringLiteral("name")).toString(), QStringLiteral("then"));
        QCOMPARE(straightCommands.at(2).toMap().value(QStringLiteral("name")).toString(), QStringLiteral("turn"));
    }

    static void roundaboutApproach(RoutePlanner &planner, QGeoPositionInfo &fix, QSignalSpy &speech,
                                   QSignalSpy &recorded, RouteProgress::Update &approach)
    {
        approach.spokenDistance = 250;
        approach.followingDistance = 50;
        planner.m_announcements.reset();
        planner.announce(approach, fix);
        QCOMPARE(recorded.size(), 1);
        const auto approachCommands = recorded.takeFirst().at(1).toList();
        QCOMPARE(approachCommands.size(), 1);
        QCOMPARE(approachCommands.first().toMap().value(QStringLiteral("name")).toString(), QStringLiteral("turn"));
        QCOMPARE(approachCommands.first().toMap().value(QStringLiteral("args")).toList().first().toString(),
                 QStringLiteral("left"));
        QVERIFY(speech.isEmpty());

        // An unsupported first turn still falls back instead of losing it.
        planner.m_result.m_route.steps[0].turn = QStringLiteral("unknown");
        planner.m_announcements.reset();
        planner.announce(approach, fix);
        QVERIFY(recorded.isEmpty());
        QCOMPARE(speech.size(), 1);
        speech.clear();

        // At turn-now the following roundabout is a full maneuver, not a bear cue.
        planner.m_result.m_route.steps[0].turn = QStringLiteral("TL");
        approach.spokenDistance = 10;
        planner.m_announcements.reset();
        planner.announce(approach, fix);
        QCOMPARE(recorded.size(), 1);
        const auto nowCommands = recorded.takeFirst().at(1).toList();
        QCOMPARE(nowCommands.size(), 3);
        QCOMPARE(nowCommands.at(1).toMap().value(QStringLiteral("name")).toString(), QStringLiteral("then"));
        QCOMPARE(nowCommands.at(2).toMap().value(QStringLiteral("name")).toString(), QStringLiteral("roundabout"));

        // At turn-now a straight continuation is not another spoken maneuver.
        planner.m_result.m_route.steps[1].turn = QStringLiteral("C");
        planner.m_announcements.reset();
        planner.announce(approach, fix);
        QCOMPARE(recorded.size(), 1);
        const auto turnBeforeStraight = recorded.takeFirst().at(1).toList();
        QCOMPARE(turnBeforeStraight.size(), 1);
        QCOMPARE(turnBeforeStraight.first().toMap().value(QStringLiteral("name")).toString(), QStringLiteral("turn"));
        QVERIFY(speech.isEmpty());
    }

    static void followingExitAndUTurn(RoutePlanner &planner, QGeoPositionInfo &fix, QSignalSpy &speech,
                                      QSignalSpy &recorded, RouteProgress::Update &approach)
    {
        // VoiceRouter.playMakeTurn uses turn, not takeExit, for a following turn.
        planner.m_result.m_route.steps[1].turn = QStringLiteral("TR");
        for (bool enabled : {true, false}) {
            planner.setSpeakExitNumbers(enabled);
            for (const auto &ref : {QStringLiteral("12"), QStringLiteral("24A")}) {
                planner.m_result.m_route.steps[1].exitRef = ref;
                planner.m_announcements.reset();
                planner.announce(approach, fix);
                QCOMPARE(recorded.size(), 1);
                const auto sequence = recorded.takeFirst().at(1).toList();
                QCOMPARE(sequence.size(), 3);
                QCOMPARE(sequence.at(0).toMap().value(QStringLiteral("name")).toString(), QStringLiteral("turn"));
                QCOMPARE(sequence.at(1).toMap().value(QStringLiteral("name")).toString(), QStringLiteral("then"));
                const auto next = sequence.at(2).toMap();
                QCOMPARE(next.value(QStringLiteral("name")).toString(), QStringLiteral("turn"));
                QCOMPARE(next.value(QStringLiteral("args")).toList().first().toString(), QStringLiteral("right"));
                QVERIFY(speech.isEmpty());
            }
        }

        planner.m_result.m_route.steps[1].exitRef.clear();
        // VoiceRouter.playMakeTurn appends a following TU, but not a following TRU.
        for (const auto &turn : {QStringLiteral("TU"), QStringLiteral("TRU")}) {
            planner.m_result.m_route.steps[1].turn = turn;
            planner.m_announcements.reset();
            planner.announce(approach, fix);
            QCOMPARE(recorded.size(), 1);
            const auto commands = recorded.takeFirst().at(1).toList();
            QCOMPARE(commands.size(), turn == QLatin1String("TU") ? 3 : 1);
            QCOMPARE(commands.first().toMap().value(QStringLiteral("name")).toString(), QStringLiteral("turn"));
            if (turn == QLatin1String("TU")) {
                QCOMPARE(commands.at(1).toMap().value(QStringLiteral("name")).toString(), QStringLiteral("then"));
                QCOMPARE(commands.at(2).toMap().value(QStringLiteral("name")).toString(), QStringLiteral("make_ut"));
            }
            QVERIFY(speech.isEmpty());
        }
    }

    static void roundaboutAngle(RoutePlanner &planner, QGeoPositionInfo &fix, QSignalSpy &speech,
                                QSignalSpy &recorded, RouteProgress::Update &straight)
    {
        planner.m_result.m_route.steps = {
            {{0.003, 0}, QStringLiteral("Continue straight"), 0, 1, QStringLiteral("C")},
            {{0.003, 0.001}, QStringLiteral("Turn right"), 0, 2, QStringLiteral("TR")}
        };
        planner.m_result.m_route.steps[0].turn = QStringLiteral("RNDB3");
        planner.m_result.m_route.steps[0].instruction = QStringLiteral("Take third exit");
        straight.followingStep = -1;
        planner.m_announcements.reset();
        planner.announce(straight, fix);
        QCOMPARE(recorded.size(), 1);
        const auto roundabout = recorded.takeFirst().at(1).toList().first().toMap();
        QCOMPARE(roundabout.value(QStringLiteral("name")).toString(), QStringLiteral("roundabout"));
        QCOMPARE(roundabout.value(QStringLiteral("args")).toList().at(1).toDouble(), 0.0);
        QCOMPARE(roundabout.value(QStringLiteral("args")).toList().at(2).toInt(), 3);
        // Explicit zero and an unavailable angle both use the upstream zero default.
        planner.m_result.m_route.steps[0].turnAngle = 0.0;
        planner.m_announcements.reset();
        planner.announce(straight, fix);
        QCOMPARE(recorded.size(), 1);
        QCOMPARE(recorded.takeFirst().at(1).toList().first().toMap()
                     .value(QStringLiteral("args")).toList().at(1).toDouble(), 0.0);
        planner.m_result.m_route.steps[0].turnAngle = -137.5;
        planner.m_announcements.reset();
        planner.announce(straight, fix);
        QCOMPARE(recorded.size(), 1);
        QCOMPARE(recorded.takeFirst().at(1).toList().first().toMap()
                     .value(QStringLiteral("args")).toList().at(1).toDouble(), -137.5);
        planner.m_result.m_route.steps[0].turn = QStringLiteral("RNLB2");
        planner.m_result.m_route.steps[0].turnAngle = 137.5;
        planner.m_announcements.reset();
        planner.announce(straight, fix);
        QCOMPARE(recorded.size(), 1);
        const auto leftRoundabout = recorded.takeFirst().at(1).toList().first().toMap();
        QCOMPARE(leftRoundabout.value(QStringLiteral("name")).toString(), QStringLiteral("roundabout"));
        QCOMPARE(leftRoundabout.value(QStringLiteral("args")).toList().at(1).toDouble(), 137.5);
        QCOMPARE(leftRoundabout.value(QStringLiteral("args")).toList().at(2).toInt(), 2);
        for (const auto &invalid : {QStringLiteral("RNLB"), QStringLiteral("RNLB0"), QStringLiteral("RNLBx")}) {
            planner.m_result.m_route.steps[0].turn = invalid;
            planner.m_announcements.reset();
            planner.announce(straight, fix);
            QVERIFY(recorded.isEmpty());
            QCOMPARE(speech.size(), 1);
            QVERIFY(speech.takeFirst().first().toString().contains(QStringLiteral("third exit")));
        }
        planner.m_result.m_route.steps[0].turn = QStringLiteral("RNDB");
        planner.m_announcements.reset();
        planner.announce(straight, fix);
        QVERIFY(recorded.isEmpty());
        QCOMPARE(speech.size(), 1);
    }
};

void SpokenManeuverTest::obsoleteRetry()
{
    MapViewTest::SpeechExamples::obsoleteRetry();
}

void SpokenManeuverTest::repeatWindow()
{
    MapViewTest::SpeechExamples::repeatWindow();
}

void SpokenManeuverTest::followingStreet()
{
    MapViewTest::SpeechExamples::followingStreet();
}

void SpokenManeuverTest::emptyInstruction()
{
    MapViewTest::SpeechExamples::emptyInstruction();
}

void SpokenManeuverTest::repeatTurnAround()
{
    MapViewTest::SpeechExamples::repeatTurnAround();
}

void SpokenManeuverTest::repeatWhileOffRoute()
{
    MapViewTest::SpeechExamples::repeatWhileOffRoute();
}

// VoiceRouter.updateStatus announces a close straight intermediate after
// the current turn; a sufficiently distant intermediate must wait.
void SpokenManeuverTest::intermediateAt50m()
{
    MapViewTest::SpeechExamples::intermediateDistance(50.0);
}

void SpokenManeuverTest::intermediateAt200m()
{
    MapViewTest::SpeechExamples::intermediateDistance(200.0);
}

void SpokenManeuverTest::intermediateAt230m()
{
    MapViewTest::SpeechExamples::intermediateDistance(230.0);
}

void SpokenManeuverTest::intermediateAt435m()
{
    MapViewTest::SpeechExamples::intermediateDistance(435.0);
}

void SpokenManeuverTest::associatedStop()
{
    MapViewTest::SpeechExamples::associatedStop();
}

void MapViewTest::speaksNamedRouteTurns()
{
    RoutePlanner planner;
    SpeechExamples::walkingTiming(planner);
    if (QTest::currentTestFailed()) return;
    planner.setProfile(QStringLiteral("car"));
    planner.m_announcements.reset();
    planner.m_result.m_route.points = {{0, 0}, {0.003, 0}, {0.003, 0.003}};
    planner.m_result.m_route.steps = {
        {{0.003, 0}, QStringLiteral("Turn left"), 333, 1, QStringLiteral("TL"), false, {},
         QStringLiteral("Main Street"), QStringLiteral("A12"), QStringLiteral("24A")}
    };
    planner.m_progressSession.matcher().reset(planner.m_result.m_route);
    QSignalSpy speech(&planner, &RoutePlanner::speak);
    QGeoPositionInfo fix({0, 0.001}, QDateTime::currentDateTimeUtc());
    fix.setAttribute(QGeoPositionInfo::GroundSpeed, 12.5);
    fix.setAttribute(QGeoPositionInfo::Direction, 90);
    auto progress = planner.m_progressSession.matcher().advance(fix, planner.m_result.m_route, 12);
    SpeechExamples::spokenStreet(planner, progress, fix, speech);
    if (QTest::currentTestFailed()) return;
    planner.setAvailableVoiceEngines({QStringLiteral("recorded:en_0.voice.zip")});
    planner.setVoiceProvider(QStringLiteral("recorded:en_0.voice.zip"));
    QSignalSpy recorded(&planner, &RoutePlanner::speakCommands);
    SpeechExamples::recordedExit(planner, progress, fix, recorded);
    if (QTest::currentTestFailed()) return;
    auto farProgress = progress;
    SpeechExamples::continueToExit(planner, fix, recorded, farProgress);
    if (QTest::currentTestFailed()) return;
    SpeechExamples::alphanumericFallback(planner, progress, fix, speech, recorded, farProgress);
    if (QTest::currentTestFailed()) return;
    SpeechExamples::periodicReminder(planner, progress, fix, speech);
    if (QTest::currentTestFailed()) return;
    SpeechExamples::currentRoadAndExit(planner, progress, fix, speech, recorded);
    if (QTest::currentTestFailed()) return;
    planner.m_result.m_route.steps = {
        {{0.003, 0}, QStringLiteral("Continue straight"), 0, 1, QStringLiteral("C")},
        {{0.003, 0.001}, QStringLiteral("Turn right"), 0, 2, QStringLiteral("TR")}
    };
    auto straight = progress;
    straight.spokenStep = 0;
    straight.spokenDistance = 10;
    straight.followingStep = 1;
    straight.followingDistance = 50;
    SpeechExamples::followingTurn(planner, fix, recorded, straight);
    if (QTest::currentTestFailed()) return;
    // Android preserves the first turn-in command when the next turn is a
    // roundabout, for which there is no "then bear" preparation.
    planner.m_result.m_route.steps = {
        {{0.003, 0}, QStringLiteral("Turn left"), 0, 1, QStringLiteral("TL")},
        {{0.003, 0.001}, QStringLiteral("Roundabout"), 0, 2, QStringLiteral("RNDB2")}
    };
    auto approach = straight;
    SpeechExamples::roundaboutApproach(planner, fix, speech, recorded, approach);
    if (QTest::currentTestFailed()) return;
    SpeechExamples::followingExitAndUTurn(planner, fix, speech, recorded, approach);
    if (QTest::currentTestFailed()) return;
    SpeechExamples::roundaboutAngle(planner, fix, speech, recorded, straight);
}
