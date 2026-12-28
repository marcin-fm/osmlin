#include "mapview/routing/TrackTargetTest.h"
#include "settings/ApplicationProfiles.h"
#include "places/Favorites.h"
#include "routing/RouteAlarm.h"
#include "routing/places/RoutePlaces.h"
#include "routing/RoutePlanner.h"
#include "MapViewTest.h"

#include <QFile>
#include <QSettings>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

void MapViewTest::filtersRouteAlarmsByProfileAndSpokenWarnings()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());

    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    Favorites favorites(directory.filePath(QStringLiteral("favorites.gpx")));
    ApplicationProfiles profiles(settings);
    RoutePlaces places(settings, profiles, favorites);
    RoutePlanner planner;
    planner.setSettings(settings);
    places.setPlanner(&planner);
    using AlarmType = RouteProvider::AlarmType;

    // The alarm rows are synthetic; publish them directly without starting a
    // native route calculation.
    planner.m_result.m_route.points = {{0, 0}, {0.001, 0}, {0.0015, 0}, {0.0025, 0},
                              {0.003, 0}, {0.0032, 0}, {0.0035, 0}};
    places.m_route = planner.m_result.m_route.points;
    QVERIFY(places.setVisibleAlarmType(RoutePlaces::Cameras, true));
    planner.m_result.m_route.alarms = {{AlarmType::SpeedCamera, 1, 1},
                              {AlarmType::PedestrianCrossing, 1, 1},
                              {AlarmType::Tunnel, 1, 1},
                              {AlarmType::Stop, 1, 1},
                              {AlarmType::RailwayCrossing, 1, 1}};
    for (const auto warning : {RoutePlanner::Cameras, RoutePlanner::Pedestrians,
                               RoutePlanner::Tunnels, RoutePlanner::TrafficWarnings})
        planner.setSpokenWarning(warning, false);
    for (const auto category : {RoutePlaces::Cameras, RoutePlaces::Pedestrians,
                                RoutePlaces::Tunnels, RoutePlaces::Traffic})
        QVERIFY(places.setVisibleAlarmType(category, false));
    const auto countAlarms = [&places] {
        int count = 0;
        for (const auto &row : places.places())
            count += row.toMap().value(QStringLiteral("alarm")).toBool();
        return count;
    };
    places.publish();
    QCOMPARE(countAlarms(), 1);
    QVERIFY(places.setVisibleAlarmType(RoutePlaces::Cameras, true));
    QCOMPARE(countAlarms(), 2);
    planner.setSpokenWarning(RoutePlanner::Pedestrians, true);
    QCOMPARE(countAlarms(), 3);
    planner.setSpokenWarning(RoutePlanner::Pedestrians, false);
    QCOMPARE(countAlarms(), 2);
    QVERIFY(!places.setVisibleAlarmType(static_cast<RoutePlaces::VisibleAlarm>(3), true));
    QCOMPARE(countAlarms(), 2);
    RoutePlaces restored(settings, profiles, favorites);
    QCOMPARE(restored.visibleAlarmTypes(), int(RoutePlaces::Cameras));
    profiles.setActive(QStringLiteral("car"));
    QCOMPARE(restored.visibleAlarmTypes(), int(RoutePlaces::Traffic | RoutePlaces::Pedestrians | RoutePlaces::Tunnels));
    profiles.setActive(QStringLiteral("default"));
    QCOMPARE(restored.visibleAlarmTypes(), int(RoutePlaces::Cameras));
}

void TrackTargetTest::rejectsUnwritableAlarmPreferencesSilently()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    Favorites favorites(directory.filePath(QStringLiteral("favorites.gpx")));
    const QString invalidSettingsPath = directory.filePath(QStringLiteral("not-a-directory/settings.ini"));
    QFile blockingFile(directory.filePath(QStringLiteral("not-a-directory")));
    QVERIFY(blockingFile.open(QIODevice::WriteOnly));
    blockingFile.close();
    QSettings failingSettings(invalidSettingsPath, QSettings::IniFormat);
    ApplicationProfiles failingProfiles(failingSettings);
    RoutePlaces failing(failingSettings, failingProfiles, favorites);
    const int beforeFailure = failing.visibleAlarmTypes();
    QSignalSpy failureSignals(&failing, &RoutePlaces::optionsChanged);
    QVERIFY(!failing.setVisibleAlarmType(RoutePlaces::Cameras, true));
    QCOMPARE(failing.visibleAlarmTypes(), beforeFailure);
    QCOMPARE(failureSignals.count(), 0);
}

void MapViewTest::throttlesHazardWarningsAfterClockRollback()
{
    RoutePlanner hazardClock;
    hazardClock.m_result.m_route.points = {{0, 0}, {0.0005, 0}, {0.003, 0}, {0.006, 0}, {0.009, 0}};
    hazardClock.m_result.m_route.alarms = {{RouteProvider::AlarmType::Hazard, 1, 1},
                                 {RouteProvider::AlarmType::Hazard, 2, 2},
                                 {RouteProvider::AlarmType::Hazard, 3, 3}};
    hazardClock.m_progressSession.matcher().reset(hazardClock.m_result.m_route);
    QSignalSpy hazardSpeech(&hazardClock, &RoutePlanner::speak);
    QGeoPositionInfo hazardFix({0, 0}, QDateTime::fromMSecsSinceEpoch(100000));
    hazardFix.setAttribute(QGeoPositionInfo::GroundSpeed, 12.5);
    auto hazardProgress = hazardClock.m_progressSession.matcher().advance(hazardFix, hazardClock.m_result.m_route, 12);
    hazardClock.announceWarnings(hazardProgress, hazardFix);
    QCOMPARE(hazardSpeech.size(), 1);
    hazardSpeech.clear();
    hazardFix.setCoordinate({0, 0.0026});
    hazardFix.setTimestamp(QDateTime::fromMSecsSinceEpoch(10000));
    hazardProgress = hazardClock.m_progressSession.matcher().advance(hazardFix, hazardClock.m_result.m_route, 12);
    hazardClock.announceWarnings(hazardProgress, hazardFix);
    QVERIFY(hazardSpeech.isEmpty());
    hazardFix.setCoordinate({0, 0.0056});
    hazardFix.setTimestamp(QDateTime::fromMSecsSinceEpoch(41000));
    hazardProgress = hazardClock.m_progressSession.matcher().advance(hazardFix, hazardClock.m_result.m_route, 12);
    hazardClock.announceWarnings(hazardProgress, hazardFix);
    QCOMPARE(hazardSpeech.size(), 1);
}

void MapViewTest::filtersCameraAndRailCrossings()
{
    // Closely spaced cameras share one Android filter; rail crossings use
    // their own 50 m filter. Suppressed points must not become the reference.
    RoutePlanner duplicates;
    duplicates.setSpokenWarning(RoutePlanner::Cameras, true);
    duplicates.m_result.m_route.points = {{0, 0}, {0.001, 0}, {0.0015, 0}, {0.0025, 0},
                                 {0.004, 0}, {0.0042, 0}, {0.0046, 0}, {0.01, 0}};
    using Alarm = RouteProvider::AlarmType;
    duplicates.m_result.m_route.alarms = {{Alarm::SpeedCamera, 1, 1}, {Alarm::RedLightCamera, 2, 2},
                                  {Alarm::RedLightCamera, 3, 3}, {Alarm::RailwayCrossing, 4, 4},
                                  {Alarm::RailwayCrossing, 5, 5}, {Alarm::RailwayCrossing, 6, 6}};
    duplicates.m_progressSession.matcher().reset(duplicates.m_result.m_route);
    QSignalSpy duplicateSpeech(&duplicates, &RoutePlanner::speak);
    auto duplicateFix = QGeoPositionInfo(QGeoCoordinate(0, 0), QDateTime::fromMSecsSinceEpoch(100000));
    duplicateFix.setAttribute(QGeoPositionInfo::GroundSpeed, 12.5);
    for (double longitude : {0.0, 0.0007, 0.0018, 0.0028, 0.0036, 0.0043}) {
        duplicateFix.setCoordinate(QGeoCoordinate(0, longitude));
        const auto progress = duplicates.m_progressSession.matcher().advance(duplicateFix, duplicates.m_result.m_route, 12);
        duplicates.announceWarnings(progress, duplicateFix);
    }
    QStringList duplicateMessages;
    for (const auto &event : duplicateSpeech)
        duplicateMessages << event.first().toString();
    QCOMPARE(duplicateMessages.filter(RouteProvider::alarmName(Alarm::SpeedCamera)).size(), 1);
    QCOMPARE(duplicateMessages.filter(RouteProvider::alarmName(Alarm::RedLightCamera)).size(), 1);
    QCOMPARE(duplicateMessages.filter(RouteProvider::alarmName(Alarm::RailwayCrossing)).size(), 2);
    QCOMPARE(duplicates.duplicateAlarmIndexes(), (QSet<qsizetype>{1, 4}));
    duplicates.m_result.m_route.points[2] = {0.003, 0};
    QCOMPARE(duplicates.duplicateAlarmIndexes(), (QSet<qsizetype>{2, 4}));
    duplicates.m_result.m_route.alarms[1].type = Alarm::Stop;
    QCOMPARE(duplicates.duplicateAlarmIndexes(), (QSet<qsizetype>{4}));
    // Both eligible alarms must be marked before synchronous speech reentry.
    RoutePlanner planner;
    planner.m_result.m_route.points = {{0, 0}, {0.0002, 0}, {0.0003, 0}, {0.01, 0}};
    planner.m_result.m_route.alarms = {{Alarm::Stop, 1, 1}, {Alarm::TollBooth, 2, 2}};
    planner.m_progressSession.matcher().reset(planner.m_result.m_route);
    QGeoPositionInfo fix({0, 0}, QDateTime::fromMSecsSinceEpoch(100000));
    fix.setAttribute(QGeoPositionInfo::GroundSpeed, 12.5);
    const auto progress = planner.m_progressSession.matcher().advance(fix, planner.m_result.m_route, 12);
    QSignalSpy speech(&planner, &RoutePlanner::speak);
    int calls = 0;
    connect(&planner, &RoutePlanner::speak, &planner, [&](const QString &) {
        if (++calls == 1)
            planner.announceWarnings(progress, fix);
    });
    planner.announceWarnings(progress, fix);
    QCOMPARE(speech.size(), 1);
    QVERIFY(speech.first().first().toString().contains(RouteProvider::alarmName(Alarm::Stop)));
    planner.announceWarnings(progress, fix);
    QCOMPARE(speech.size(), 1);
    planner.resetRouteWarnings();
    planner.announceWarnings(progress, fix);
    QCOMPARE(speech.size(), 2);
}

void MapViewTest::waitsForTunnelEntrance()
{
    // Tunnel spans are not announced until Android's current route node reaches
    // the entrance. A point alarm before it must still be announced.
    RoutePlanner tunnelPlanner;
    tunnelPlanner.m_result.m_route.points = {{0, 0}, {0.0005, 0}, {0.001, 0}, {0.002, 0}, {0.005, 0}};
    tunnelPlanner.m_result.m_route.alarms = {{RouteProvider::AlarmType::Stop, 1, 1},
                                    {RouteProvider::AlarmType::Tunnel, 2, 3}};
    tunnelPlanner.setSpokenWarning(RoutePlanner::Tunnels, true);
    tunnelPlanner.m_state = RoutePlanner::Ready;
    tunnelPlanner.startGuidance();
    QSignalSpy tunnelSpeech(&tunnelPlanner, &RoutePlanner::speak);
    QGeoPositionInfo tunnelFix(QGeoCoordinate(0, 0), QDateTime::fromMSecsSinceEpoch(100000));
    tunnelFix.setAttribute(QGeoPositionInfo::GroundSpeed, 14);
    tunnelPlanner.updatePosition(tunnelFix);
    qInfo() << "Tunnel approach progress:" << tunnelPlanner.m_progressSession.measured().currentNode
            << tunnelPlanner.m_progressSession.measured().matchedEdge
            << tunnelPlanner.m_progressSession.measured().remaining
            << tunnelPlanner.m_progressSession.measured().arrived;
    QCOMPARE(tunnelPlanner.m_progressSession.measured().currentNode, 0);
    QCOMPARE(tunnelSpeech.count(), 1);
    QVERIFY(tunnelSpeech.takeFirst().first().toString().contains(RouteProvider::alarmName(RouteProvider::AlarmType::Stop)));
    tunnelFix.setCoordinate(QGeoCoordinate(0, 0.0003));
    tunnelFix.setTimestamp(QDateTime::fromMSecsSinceEpoch(101000));
    tunnelPlanner.updatePosition(tunnelFix);
    qInfo() << "Tunnel before-entry progress:" << tunnelPlanner.m_progressSession.measured().currentNode
            << tunnelPlanner.m_progressSession.measured().matchedEdge
            << tunnelPlanner.m_progressSession.measured().remaining
            << tunnelPlanner.m_progressSession.measured().arrived;
    QVERIFY(tunnelPlanner.m_progressSession.measured().currentNode < 2);
    for (const auto &event : tunnelSpeech)
        QVERIFY2(!event.first().toString().contains(RouteProvider::alarmName(RouteProvider::AlarmType::Tunnel)),
                 qPrintable(event.first().toString()));
    tunnelSpeech.clear();
    tunnelFix.setCoordinate(QGeoCoordinate(0, 0.0007));
    tunnelFix.setTimestamp(QDateTime::fromMSecsSinceEpoch(102000));
    tunnelPlanner.updatePosition(tunnelFix);
    qInfo() << "Tunnel entry-node progress:" << tunnelPlanner.m_progressSession.measured().currentNode
            << tunnelPlanner.m_progressSession.measured().matchedEdge
            << tunnelPlanner.m_progressSession.measured().remaining
            << tunnelPlanner.m_progressSession.measured().arrived;
    QCOMPARE(tunnelPlanner.m_progressSession.measured().currentNode, 2);
    QCOMPARE(tunnelSpeech.count(), 1);
    QVERIFY(tunnelSpeech.takeFirst().first().toString().contains(RouteProvider::alarmName(RouteProvider::AlarmType::Tunnel)));
    tunnelFix.setCoordinate(QGeoCoordinate(0, 0.0025));
    tunnelFix.setTimestamp(QDateTime::fromMSecsSinceEpoch(103000));
    tunnelPlanner.updatePosition(tunnelFix);
    qInfo() << "Tunnel exit progress:" << tunnelPlanner.m_progressSession.measured().currentNode
            << tunnelPlanner.m_progressSession.measured().matchedEdge
            << tunnelPlanner.m_progressSession.measured().remaining
            << tunnelPlanner.m_progressSession.measured().arrived;
    QVERIFY(!tunnelPlanner.m_progressSession.measured().arrived);
    for (const auto &event : tunnelSpeech)
        QVERIFY2(!event.first().toString().contains(RouteProvider::alarmName(RouteProvider::AlarmType::Tunnel)),
                 qPrintable(event.first().toString()));
}

void MapViewTest::handlesTerminalTunnelWarnings()
{
    // Android leaves the last index unset when the route ends in a tunnel.
    // Its announcement is eligible on approach, unlike the bounded tunnel above.
    RoutePlanner terminal;
    terminal.m_result.m_route.points = {{0, 0}, {0.0005, 0}, {0.001, 0}, {0.003, 0}};
    terminal.m_result.m_route.alarms = {{RouteProvider::AlarmType::Tunnel, 2, 3}};
    terminal.m_result.m_route.updateTerminalTunnelWarnings();
    QVERIFY(terminal.m_result.m_route.alarms.first().terminalTunnel);
    // Appending a non-tunnel route part makes the former terminal span interior.
    terminal.m_result.m_route.points.append({0.005, 0});
    terminal.m_result.m_route.updateTerminalTunnelWarnings();
    QVERIFY(!terminal.m_result.m_route.alarms.first().terminalTunnel);
    // Trimming the final route back into the tunnel makes it terminal again.
    terminal.m_result.m_route.points.resize(4);
    terminal.m_result.m_route.alarms.first().last = 3;
    terminal.m_result.m_route.updateTerminalTunnelWarnings();
    QVERIFY(terminal.m_result.m_route.alarms.first().terminalTunnel);
    terminal.setSpokenWarning(RoutePlanner::Tunnels, true);
    terminal.m_state = RoutePlanner::Ready;
    terminal.startGuidance();
    QSignalSpy terminalSpeech(&terminal, &RoutePlanner::speak);
    QGeoPositionInfo terminalFix(QGeoCoordinate(0, 0), QDateTime::fromMSecsSinceEpoch(100000));
    terminalFix.setAttribute(QGeoPositionInfo::GroundSpeed, 14);
    terminal.updatePosition(terminalFix);
    QCOMPARE(terminal.m_progressSession.measured().currentNode, 0);
    QCOMPARE(terminalSpeech.count(), 1);
    QVERIFY(terminalSpeech.takeFirst().first().toString().contains(RouteProvider::alarmName(RouteProvider::AlarmType::Tunnel)));
    terminalFix.setCoordinate(QGeoCoordinate(0, 0.0015));
    terminalFix.setTimestamp(QDateTime::fromMSecsSinceEpoch(101000));
    terminal.updatePosition(terminalFix);
    for (const auto &event : terminalSpeech)
        QVERIFY(!event.first().toString().contains(RouteProvider::alarmName(RouteProvider::AlarmType::Tunnel)));

    // First acquisition after the tunnel's starting node must not issue a stale warning.
    RoutePlanner lateTerminal;
    lateTerminal.m_result.m_route = terminal.m_result.m_route;
    lateTerminal.setSpokenWarning(RoutePlanner::Tunnels, true);
    lateTerminal.m_state = RoutePlanner::Ready;
    lateTerminal.startGuidance();
    QSignalSpy lateTerminalSpeech(&lateTerminal, &RoutePlanner::speak);
    lateTerminal.updatePosition(terminalFix);
    QVERIFY(lateTerminal.m_progressSession.measured().currentNode > 2);
    for (const auto &event : lateTerminalSpeech)
        QVERIFY(!event.first().toString().contains(RouteProvider::alarmName(RouteProvider::AlarmType::Tunnel)));
}

void MapViewTest::shortensCrossingWarningRangeNearRoundabouts()
{
    // A later pedestrian crossing near a roundabout uses the short radius.
    // Exercise the same location-update path as live guidance.
    RoutePlanner roundabout;
    roundabout.m_result.m_route.points = {{0, 0}, {0.0001, 0}, {0.001, 0}, {0.003, 0}};
    roundabout.m_result.m_route.steps = {{{0.003, 0}, QStringLiteral("Roundabout"), 0, 3,
                                QStringLiteral("RNLB1")}};
    roundabout.m_result.m_route.alarms = {{RouteProvider::AlarmType::Stop, 1, 1},
                                 {RouteProvider::AlarmType::PedestrianCrossing, 2, 2}};
    roundabout.m_state = RoutePlanner::Ready;
    roundabout.startGuidance();
    QSignalSpy roundaboutSpeech(&roundabout, &RoutePlanner::speak);
    auto roundaboutFix = QGeoPositionInfo(QGeoCoordinate(0, 0), QDateTime::fromMSecsSinceEpoch(100000));
    roundaboutFix.setAttribute(QGeoPositionInfo::GroundSpeed, 12.5);
    roundabout.updatePosition(roundaboutFix);
    QStringList early;
    for (const auto &event : roundaboutSpeech)
        early << event.first().toString();
    QVERIFY(early.join(' ').contains(RouteProvider::alarmName(RouteProvider::AlarmType::Stop)));
    QVERIFY(!early.join(' ').contains(RouteProvider::alarmName(RouteProvider::AlarmType::PedestrianCrossing)));
    roundaboutSpeech.clear();
    roundaboutFix.setCoordinate(QGeoCoordinate(0, 0.0003));
    roundaboutFix.setTimestamp(QDateTime::fromMSecsSinceEpoch(101000));
    roundabout.updatePosition(roundaboutFix);
    QStringList later;
    for (const auto &event : roundaboutSpeech)
        later << event.first().toString();
    QVERIFY(later.join(' ').contains(RouteProvider::alarmName(RouteProvider::AlarmType::PedestrianCrossing)));
    RoutePlanner disabledCrossing;
    disabledCrossing.m_result.m_route = roundabout.m_result.m_route;
    disabledCrossing.setSpokenWarning(RoutePlanner::Pedestrians, false);
    disabledCrossing.m_state = RoutePlanner::Ready;
    disabledCrossing.startGuidance();
    QSignalSpy disabledSpeech(&disabledCrossing, &RoutePlanner::speak);
    roundaboutFix.setCoordinate(QGeoCoordinate(0, 0));
    disabledCrossing.updatePosition(roundaboutFix);
    roundaboutFix.setCoordinate(QGeoCoordinate(0, 0.0003));
    disabledCrossing.updatePosition(roundaboutFix);
    for (const auto &event : disabledSpeech)
        QVERIFY(!event.first().toString().contains(RouteProvider::alarmName(RouteProvider::AlarmType::PedestrianCrossing)));
}
