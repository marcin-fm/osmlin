#include "settings/ApplicationProfiles.h"
#include "places/Favorites.h"
#include "routing/RouteAlarm.h"
#include "routing/RoutePlaces.h"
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
    planner.m_route.points = {{0, 0}, {0.001, 0}, {0.0015, 0}, {0.0025, 0},
                              {0.003, 0}, {0.0032, 0}, {0.0035, 0}};
    places.m_route = planner.m_route.points;
    QVERIFY(places.setVisibleAlarmType(RoutePlaces::Cameras, true));
    planner.m_route.alarms = {{AlarmType::SpeedCamera, 1, 1},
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
