#include "MapViewTest.h"
#include "SpokenManeuverTest.h"
#include "routing/announcements/RouteAnnouncements.h"
#include "routing/RoutePlanner.h"
#include "routing/RouteProgress.h"
#include "routing/RouteProvider.h"
#include "settings/ApplicationProfiles.h"
#include "settings/UnitFormatter.h"

#include <QDateTime>
#include <QGeoPositionInfo>
#include <QSettings>
#include <QTemporaryDir>
#include <QtTest>

void MapViewTest::timesRecordedSpeedWarnings()
{
    RoutePlanner speedPlanner;
    speedPlanner.setAvailableVoiceEngines({QStringLiteral("recorded:en_0.voice.zip")});
    speedPlanner.setVoiceProvider(QStringLiteral("recorded:en_0.voice.zip"));
    speedPlanner.setSpokenWarning(RoutePlanner::SpeedLimit, true);
    speedPlanner.m_result.m_route.points = {{0, 0}, {0.005, 0}};
    speedPlanner.m_result.m_route.roads = {{{}, 0, 1, 50.0 / 3.6}};
    speedPlanner.m_progressSession.matcher().reset(speedPlanner.m_result.m_route);
    QSignalSpy speedCommands(&speedPlanner, &RoutePlanner::speakCommands);
    QGeoPositionInfo recordedSpeedFix(QGeoCoordinate(0, 0.001), QDateTime::fromMSecsSinceEpoch(100000));
    recordedSpeedFix.setAttribute(QGeoPositionInfo::GroundSpeed, 70.0 / 3.6);
    const auto recordedSpeedProgress = speedPlanner.m_progressSession.matcher().advance(recordedSpeedFix, speedPlanner.m_result.m_route, 12);
    speedPlanner.announceWarnings(recordedSpeedProgress, recordedSpeedFix);
    QVERIFY(speedCommands.isEmpty());
    recordedSpeedFix.setTimestamp(QDateTime::fromMSecsSinceEpoch(105001));
    speedPlanner.announceWarnings(recordedSpeedProgress, recordedSpeedFix);
    QCOMPARE(speedCommands.size(), 1);
    speedPlanner.m_announcements.resetSpeedWarning();
    speedCommands.clear();
    recordedSpeedFix.setTimestamp(QDateTime::fromMSecsSinceEpoch(600000));
    speedPlanner.announceWarnings(recordedSpeedProgress, recordedSpeedFix);
    speedPlanner.setSpokenWarning(RoutePlanner::SpeedLimit, false);
    recordedSpeedFix.setTimestamp(QDateTime::fromMSecsSinceEpoch(610000));
    speedPlanner.announceWarnings(recordedSpeedProgress, recordedSpeedFix);
    QVERIFY(speedCommands.isEmpty());
    speedPlanner.setSpokenWarning(RoutePlanner::SpeedLimit, true);
    speedPlanner.announceWarnings(recordedSpeedProgress, recordedSpeedFix);
    QVERIFY(speedCommands.isEmpty());
    recordedSpeedFix.setTimestamp(QDateTime::fromMSecsSinceEpoch(615001));
    speedPlanner.announceWarnings(recordedSpeedProgress, recordedSpeedFix);
    QCOMPARE(speedCommands.size(), 1);
    const auto speedCommand = speedCommands.first().at(1).toList().first().toMap();
    QCOMPARE(speedCommand.value(QStringLiteral("name")).toString(), QStringLiteral("speed_alarm"));
    QCOMPARE(speedCommand.value(QStringLiteral("args")).toList().first().toInt(), 50);
    QCOMPARE(speedCommand.value(QStringLiteral("args")).toList().at(1).toDouble(), 70.0 / 3.6);
    QTemporaryDir speedDirectory;
    QVERIFY(speedDirectory.isValid());
    QSettings speedSettings(speedDirectory.filePath(QStringLiteral("units.ini")), QSettings::IniFormat);
    ApplicationProfiles speedProfiles(speedSettings);
    speedPlanner.setApplicationProfiles(&speedProfiles);
    const QList<QPair<UnitFormatter::SpeedUnit, int>> speedUnits = {
        {UnitFormatter::KilometersPerHour, 50}, {UnitFormatter::MilesPerHour, 31},
        {UnitFormatter::MinutesPerMile, 31}, {UnitFormatter::Knots, 31},
        {UnitFormatter::MetersPerSecond, 50}, {UnitFormatter::MinutesPerKilometer, 50}
    };
    for (const auto &[unit, expected] : speedUnits) {
        speedProfiles.setSpeedUnit(unit);
        speedPlanner.m_announcements.resetSpeedWarning();
        speedCommands.clear();
        recordedSpeedFix.setTimestamp(QDateTime::fromMSecsSinceEpoch(200000));
        speedPlanner.announceWarnings(recordedSpeedProgress, recordedSpeedFix);
        recordedSpeedFix.setTimestamp(QDateTime::fromMSecsSinceEpoch(205001));
        speedPlanner.announceWarnings(recordedSpeedProgress, recordedSpeedFix);
        QCOMPARE(speedCommands.size(), 1);
        const auto args = speedCommands.first().at(1).toList().first().toMap()
                              .value(QStringLiteral("args")).toList();
        QCOMPARE(args.first().toInt(), expected);
        QCOMPARE(args.at(1).toDouble(), 70.0 / 3.6);
    }
    speedProfiles.setSpeedUnit(UnitFormatter::MilesPerHour);
    speedSettings.sync();
    QCOMPARE(speedSettings.status(), QSettings::NoError);
    QSettings reloadedSpeedSettings(speedDirectory.filePath(QStringLiteral("units.ini")), QSettings::IniFormat);
    ApplicationProfiles reloadedSpeedProfiles(reloadedSpeedSettings);
    QCOMPARE(reloadedSpeedProfiles.speedUnit(), UnitFormatter::MilesPerHour);
    speedPlanner.setApplicationProfiles(&reloadedSpeedProfiles);
    speedPlanner.m_announcements.resetSpeedWarning();
    speedCommands.clear();
    recordedSpeedFix.setTimestamp(QDateTime::fromMSecsSinceEpoch(300000));
    speedPlanner.announceWarnings(recordedSpeedProgress, recordedSpeedFix);
    recordedSpeedFix.setTimestamp(QDateTime::fromMSecsSinceEpoch(305001));
    speedPlanner.announceWarnings(recordedSpeedProgress, recordedSpeedFix);
    QCOMPARE(speedCommands.size(), 1);
    QCOMPARE(speedCommands.first().at(1).toList().first().toMap()
                 .value(QStringLiteral("args")).toList().first().toInt(), 31);
    QVERIFY(speedCommands.first().first().toString().contains(QStringLiteral("mph")));
    speedPlanner.m_announcements.resetSpeedWarning();
    speedCommands.clear();
    QGeoPositionInfo noSpeedFix(QGeoCoordinate(0, 0.001), QDateTime::fromMSecsSinceEpoch(400000));
    speedPlanner.announceWarnings(recordedSpeedProgress, noSpeedFix);
    noSpeedFix.setTimestamp(QDateTime::fromMSecsSinceEpoch(406000));
    speedPlanner.announceWarnings(recordedSpeedProgress, noSpeedFix);
    QVERIFY(speedCommands.isEmpty());
    speedPlanner.m_announcements.resetSpeedWarning();
    speedCommands.clear();
    recordedSpeedFix.setTimestamp(QDateTime::fromMSecsSinceEpoch(500000));
    speedPlanner.announceWarnings(recordedSpeedProgress, recordedSpeedFix);
    recordedSpeedFix.setTimestamp(QDateTime::fromMSecsSinceEpoch(505001));
    speedPlanner.announceWarnings(recordedSpeedProgress, recordedSpeedFix);
    QCOMPARE(speedCommands.size(), 1);
    speedCommands.clear();
    recordedSpeedFix.setTimestamp(QDateTime::fromMSecsSinceEpoch(400000));
    speedPlanner.announceWarnings(recordedSpeedProgress, recordedSpeedFix);
    QVERIFY(speedCommands.isEmpty());
    recordedSpeedFix.setTimestamp(QDateTime::fromMSecsSinceEpoch(405001));
    speedPlanner.announceWarnings(recordedSpeedProgress, recordedSpeedFix);
    QCOMPARE(speedCommands.size(), 1);
}

void SpokenManeuverTest::speedWarningIntervals()
{
    RouteAnnouncements speeding;
    QVERIFY(!speeding.speedingWarningDue(0));
    QVERIFY(!speeding.speedingWarningDue(5'000));
    QVERIFY(speeding.speedingWarningDue(5'001));
    QVERIFY(!speeding.speedingWarningDue(125'001));
    QVERIFY(!speeding.speedingWarningDue(125'002));
    QVERIFY(!speeding.speedingWarningDue(155'003));
    QVERIFY(!speeding.speedingWarningDue(155'004));
    QVERIFY(speeding.speedingWarningDue(160'005));
    QVERIFY(!speeding.speedingWarningDue(50'000));
    QVERIFY(!speeding.speedingWarningDue(55'000));
    QVERIFY(speeding.speedingWarningDue(55'001));
}

void MapViewTest::changesSpeedWarningThresholdDuringGuidance()
{
    RoutePlanner thresholdChange;
    thresholdChange.setSpokenWarning(RoutePlanner::SpeedLimit, true);
    thresholdChange.m_result.m_route.points = {{0, 0}, {0.005, 0}};
    thresholdChange.m_result.m_route.roads = {{{}, 0, 1, 50.0 / 3.6}};
    thresholdChange.m_progressSession.matcher().reset(thresholdChange.m_result.m_route);
    QSignalSpy thresholdSpeech(&thresholdChange, &RoutePlanner::speak);
    QGeoPositionInfo thresholdFix({0, 0.001}, QDateTime::fromMSecsSinceEpoch(100000));
    thresholdFix.setAttribute(QGeoPositionInfo::GroundSpeed, 70.0 / 3.6);
    const auto thresholdProgress = thresholdChange.m_progressSession.matcher().advance(thresholdFix, thresholdChange.m_result.m_route, 12);
    thresholdChange.announceWarnings(thresholdProgress, thresholdFix);
    thresholdChange.setSpeedLimitTolerance(10);
    thresholdFix.setTimestamp(QDateTime::fromMSecsSinceEpoch(106000));
    thresholdChange.announceWarnings(thresholdProgress, thresholdFix);
    QVERIFY(thresholdSpeech.isEmpty());
    thresholdFix.setTimestamp(QDateTime::fromMSecsSinceEpoch(111001));
    thresholdChange.announceWarnings(thresholdProgress, thresholdFix);
    QCOMPARE(thresholdSpeech.size(), 1);
    thresholdSpeech.clear();
    thresholdChange.setSpeedLimitTolerance(5);
    thresholdFix.setTimestamp(QDateTime::fromMSecsSinceEpoch(117000));
    thresholdChange.announceWarnings(thresholdProgress, thresholdFix);
    thresholdFix.setTimestamp(QDateTime::fromMSecsSinceEpoch(123000));
    thresholdChange.announceWarnings(thresholdProgress, thresholdFix);
    QVERIFY(thresholdSpeech.isEmpty());
    thresholdChange.m_announcements.resetSpeedWarning();
    thresholdFix.setTimestamp(QDateTime::fromMSecsSinceEpoch(200000));
    thresholdChange.announceWarnings(thresholdProgress, thresholdFix);
    thresholdChange.setVoiceMuted(true);
    thresholdFix.setTimestamp(QDateTime::fromMSecsSinceEpoch(210000));
    thresholdChange.announceWarnings(thresholdProgress, thresholdFix);
    thresholdChange.setVoiceMuted(false);
    thresholdChange.announceWarnings(thresholdProgress, thresholdFix);
    QVERIFY(thresholdSpeech.isEmpty());
    thresholdFix.setTimestamp(QDateTime::fromMSecsSinceEpoch(215001));
    thresholdChange.announceWarnings(thresholdProgress, thresholdFix);
    QCOMPARE(thresholdSpeech.size(), 1);
    thresholdSpeech.clear();
    thresholdChange.setVoiceMuted(true);
    thresholdChange.setVoiceMuted(false);
    thresholdFix.setTimestamp(QDateTime::fromMSecsSinceEpoch(221000));
    thresholdChange.announceWarnings(thresholdProgress, thresholdFix);
    thresholdFix.setTimestamp(QDateTime::fromMSecsSinceEpoch(227000));
    thresholdChange.announceWarnings(thresholdProgress, thresholdFix);
    QVERIFY(thresholdSpeech.isEmpty());
    thresholdChange.m_announcements.resetSpeedWarning();
    thresholdFix.setTimestamp(QDateTime::fromMSecsSinceEpoch(300000));
    thresholdChange.announceWarnings(thresholdProgress, thresholdFix);
    thresholdChange.setVoiceProvider(QStringLiteral("disabled"));
    thresholdFix.setTimestamp(QDateTime::fromMSecsSinceEpoch(310000));
    thresholdChange.announceWarnings(thresholdProgress, thresholdFix);
    thresholdChange.setVoiceProvider(QStringLiteral("auto"));
    thresholdChange.announceWarnings(thresholdProgress, thresholdFix);
    QVERIFY(thresholdSpeech.isEmpty());
    thresholdFix.setTimestamp(QDateTime::fromMSecsSinceEpoch(315001));
    thresholdChange.announceWarnings(thresholdProgress, thresholdFix);
    QCOMPARE(thresholdSpeech.size(), 1);
    thresholdSpeech.clear();
    thresholdChange.setVoiceProvider(QStringLiteral("disabled"));
    thresholdChange.setVoiceProvider(QStringLiteral("auto"));
    thresholdFix.setTimestamp(QDateTime::fromMSecsSinceEpoch(321000));
    thresholdChange.announceWarnings(thresholdProgress, thresholdFix);
    thresholdFix.setTimestamp(QDateTime::fromMSecsSinceEpoch(327000));
    thresholdChange.announceWarnings(thresholdProgress, thresholdFix);
    QVERIFY(thresholdSpeech.isEmpty());
}
