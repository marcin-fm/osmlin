#include "SpeechExamples.h"

void MapViewTest::SpeechExamples::obsoleteRetry()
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

void MapViewTest::SpeechExamples::repeatWindow()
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

void MapViewTest::SpeechExamples::followingStreet()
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

void MapViewTest::SpeechExamples::emptyInstruction()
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

void MapViewTest::SpeechExamples::repeatTurnAround()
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

void MapViewTest::SpeechExamples::repeatWhileOffRoute()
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

QStringList MapViewTest::SpeechExamples::commandNames(const QVariantList &commands)
    {
        QStringList names;
        for (const auto &command : commands)
            names.append(command.toMap().value(QStringLiteral("name")).toString());
        return names;
    }

void MapViewTest::SpeechExamples::intermediateDistance(double followingMetres)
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
        const auto names = commandNames(commands);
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

void MapViewTest::SpeechExamples::recordedArrival(RoutePlanner &associatedPlanner, RouteProgress::Update &associatedProgress,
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

void MapViewTest::SpeechExamples::arrivalWindows(RoutePlanner &associatedPlanner, RouteProgress::Update &associatedProgress,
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
        associatedPlanner.m_announcements.reset();
        associatedPlanner.announce(prepareProgress, atStart);
        QCOMPARE(associatedCommands.size(), 1);
        QCOMPARE(commandNames(associatedCommands.takeFirst().at(1).toList()), (QStringList{QStringLiteral("go_ahead"), QStringLiteral("and_arrive_intermediate")}));
        associatedPlanner.announce(closeFollowing, atStart);
        QCOMPARE(associatedCommands.size(), 1);
        QCOMPARE(commandNames(associatedCommands.takeFirst().at(1).toList()), (QStringList{QStringLiteral("go_ahead"), QStringLiteral("then"), QStringLiteral("bear_left")}));
        associatedPlanner.announce(closeFollowing, atStart, true);
        QCOMPARE(associatedCommands.size(), 1);
        QCOMPARE(commandNames(associatedCommands.takeFirst().at(1).toList()), (QStringList{QStringLiteral("go_ahead"), QStringLiteral("then"),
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
        QCOMPARE(commandNames(associatedCommands.takeFirst().at(1).toList()), (QStringList{QStringLiteral("go_ahead"), QStringLiteral("and_arrive_intermediate")}));
        associatedPlanner.setVoiceMuted(true);
        associatedPlanner.m_announcements.reset();
        associatedPlanner.announce(associatedProgress, atStart);
        QVERIFY(associatedCommands.isEmpty());
        associatedPlanner.setVoiceMuted(false);
        associatedPlanner.setTurnByTurnDirections(true);
        associatedPlanner.setVoiceProvider(QStringLiteral("auto"));
    }

void MapViewTest::SpeechExamples::arrivalWithoutDirections(QGeoPositionInfo &atStart)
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

void MapViewTest::SpeechExamples::setUpAssociatedStop(RoutePlanner &associatedPlanner)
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

void MapViewTest::SpeechExamples::checkRemainingStopAfterReroute(RoutePlanner &associatedPlanner)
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

void MapViewTest::SpeechExamples::associatedStop()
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
