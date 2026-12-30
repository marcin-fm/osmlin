#pragma once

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
    static void obsoleteRetry();
    static void repeatWindow();
    static void followingStreet();
    static void emptyInstruction();
    static void repeatTurnAround();
    static void repeatWhileOffRoute();
    static QStringList commandNames(const QVariantList &commands);
    static void intermediateDistance(double followingMetres);
    static void recordedArrival(RoutePlanner &associatedPlanner, RouteProgress::Update &associatedProgress,
                                QGeoPositionInfo &atStart, QSignalSpy &associatedSpeech, QSignalSpy &associatedCommands);
    static void arrivalWindows(RoutePlanner &associatedPlanner, RouteProgress::Update &associatedProgress,
                               QGeoPositionInfo &atStart, QSignalSpy &associatedSpeech, QSignalSpy &associatedCommands,
                               const QString &provider);
    static void arrivalWithoutDirections(QGeoPositionInfo &atStart);
    static void setUpAssociatedStop(RoutePlanner &associatedPlanner);
    static void checkRemainingStopAfterReroute(RoutePlanner &associatedPlanner);
    static void associatedStop();
    static void walkingTiming(RoutePlanner &planner);
    static void spokenStreet(RoutePlanner &planner, RouteProgress::Update &progress, QGeoPositionInfo &fix,
                             QSignalSpy &speech);
    static void recordedExit(RoutePlanner &planner, RouteProgress::Update &progress, QGeoPositionInfo &fix,
                             QSignalSpy &recorded);
    static void continueToExit(RoutePlanner &planner, QGeoPositionInfo &fix, QSignalSpy &recorded,
                               RouteProgress::Update &farProgress);
    static void alphanumericFallback(RoutePlanner &planner, RouteProgress::Update &progress, QGeoPositionInfo &fix,
                                     QSignalSpy &speech, QSignalSpy &recorded, RouteProgress::Update &farProgress);
    static void periodicReminder(RoutePlanner &planner, RouteProgress::Update &progress, QGeoPositionInfo &fix,
                                 QSignalSpy &speech);
    static void currentRoadAndExit(RoutePlanner &planner, RouteProgress::Update &progress, QGeoPositionInfo &fix,
                                   QSignalSpy &speech, QSignalSpy &recorded);
    static void followingTurn(RoutePlanner &planner, QGeoPositionInfo &fix, QSignalSpy &recorded,
                              RouteProgress::Update &straight);
    static void roundaboutApproach(RoutePlanner &planner, QGeoPositionInfo &fix, QSignalSpy &speech,
                                   QSignalSpy &recorded, RouteProgress::Update &approach);
    static void followingExitAndUTurn(RoutePlanner &planner, QGeoPositionInfo &fix, QSignalSpy &speech,
                                      QSignalSpy &recorded, RouteProgress::Update &approach);
    static void roundaboutAngle(RoutePlanner &planner, QGeoPositionInfo &fix, QSignalSpy &speech,
                                QSignalSpy &recorded, RouteProgress::Update &straight);
};
