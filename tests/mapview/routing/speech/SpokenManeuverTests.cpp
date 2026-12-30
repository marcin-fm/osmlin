#include "SpeechExamples.h"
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
