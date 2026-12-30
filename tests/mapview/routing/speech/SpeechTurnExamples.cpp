#include "SpeechExamples.h"

void MapViewTest::SpeechExamples::walkingTiming(RoutePlanner &planner)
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

void MapViewTest::SpeechExamples::spokenStreet(RoutePlanner &planner, RouteProgress::Update &progress, QGeoPositionInfo &fix,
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

void MapViewTest::SpeechExamples::recordedExit(RoutePlanner &planner, RouteProgress::Update &progress, QGeoPositionInfo &fix,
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

void MapViewTest::SpeechExamples::continueToExit(RoutePlanner &planner, QGeoPositionInfo &fix, QSignalSpy &recorded,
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
        QCOMPARE(commandNames(continueCommands), (QStringList{QStringLiteral("go_ahead"), QStringLiteral("then"),
                                                     QStringLiteral("take_exit")}));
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

void MapViewTest::SpeechExamples::alphanumericFallback(RoutePlanner &planner, RouteProgress::Update &progress, QGeoPositionInfo &fix,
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

void MapViewTest::SpeechExamples::periodicReminder(RoutePlanner &planner, RouteProgress::Update &progress, QGeoPositionInfo &fix,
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

void MapViewTest::SpeechExamples::currentRoadAndExit(RoutePlanner &planner, RouteProgress::Update &progress, QGeoPositionInfo &fix,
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
        QCOMPARE(commandNames(periodicCommands), (QStringList{QStringLiteral("go_ahead"), QStringLiteral("then"),
                                                     QStringLiteral("take_exit")}));
        planner.m_result.m_route.steps[0].exitRef = QStringLiteral("24A");
        planner.m_lastSpokenAt = QDateTime::currentMSecsSinceEpoch() - 61'000;
        planner.announce(progress, fix);
        QVERIFY(recorded.isEmpty());
        QCOMPARE(speech.size(), 1);
        QVERIFY(speech.takeFirst().first().toString().contains(QStringLiteral("24 A")));
        planner.setKeepInforming(0);
    }

void MapViewTest::SpeechExamples::followingTurn(RoutePlanner &planner, QGeoPositionInfo &fix, QSignalSpy &recorded,
                              RouteProgress::Update &straight)
    {
        planner.m_announcements.reset();
        recorded.clear();
        planner.announce(straight, fix);
        QCOMPARE(recorded.size(), 1);
        const auto straightCommands = recorded.takeFirst().at(1).toList();
        QCOMPARE(commandNames(straightCommands), (QStringList{QStringLiteral("go_ahead"), QStringLiteral("then"),
                                                     QStringLiteral("turn")}));
    }

void MapViewTest::SpeechExamples::roundaboutApproach(RoutePlanner &planner, QGeoPositionInfo &fix, QSignalSpy &speech,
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

void MapViewTest::SpeechExamples::followingExitAndUTurn(RoutePlanner &planner, QGeoPositionInfo &fix, QSignalSpy &speech,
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

void MapViewTest::SpeechExamples::roundaboutAngle(RoutePlanner &planner, QGeoPositionInfo &fix, QSignalSpy &speech,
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
