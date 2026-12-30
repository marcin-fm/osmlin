#include <OsmAndCore/QtExtensions.h>
#include <OsmAndCore/GpxDocument.h>

#include "mapview/routing/TrackTargetTest.h"
#include "routing/RoutePlanner.h"
#include "settings/ApplicationProfiles.h"

#include <QSettings>
#include <QTemporaryDir>
#include <QtTest>

void TrackTargetTest::replanSettingsReload_data()
{
    QTest::addColumn<bool>("pending");
    QTest::addColumn<bool>("replace");
    QTest::newRow("live") << false << false;
    QTest::newRow("pending") << true << false;
    QTest::newRow("replace-live") << false << true;
    QTest::newRow("replace-pending") << true << true;
}

void TrackTargetTest::replanSettingsReload()
{
    QFETCH(bool, pending);
    QFETCH(bool, replace);
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings original(directory.filePath("original.ini"), QSettings::IniFormat);
    QSettings other(directory.filePath("reloaded.ini"), QSettings::IniFormat);
    const auto key = QStringLiteral("navigation/activeRoute");
    const QVariantMap saved{{"profile", RouteProvider::aircraftProfile}, {"destination", QPointF(2, 1)}};
    if (pending)
        original.setValue(key, saved);
    other.setValue(key, saved);
    RoutePlanner planner;
    planner.setSettings(original);
    planner.m_state = RoutePlanner::Ready;
    planner.m_planning.targets.m_destinationSet = true;
    planner.m_planning.targets.m_start = {0, 0};
    planner.m_planning.targets.m_end = {4, 3};
    QSignalSpy successes(&planner, &RoutePlanner::routeCalculationSucceeded);
    bool reloaded = false;
    connect(&planner, &RoutePlanner::resumePendingChanged, this, [&] {
        if (reloaded)
            return;
        reloaded = true;
        QCOMPARE(planner.profile(), RouteProvider::aircraftProfile);
        planner.setSettings(other);
        if (replace)
            planner.beginTo({6, 5}, {});
    });
    planner.setProfile(RouteProvider::aircraftProfile);
    QVERIFY(reloaded);
    QCOMPARE(original.contains(key), pending);
    if (pending)
        QCOMPARE(original.value(key).toMap(), saved);
    if (replace) {
        QCOMPARE(planner.state(), RoutePlanner::PickStart);
        QCOMPARE(planner.nextTarget(), QGeoCoordinate(5, 6));
        QCOMPARE(planner.m_calculationLifecycle.scheduler.generation(), 0);
        QCOMPARE(successes.count(), 0);
        QVERIFY(!other.contains(key));
    } else {
        QTRY_COMPARE(successes.count(), 1);
        QCOMPARE(planner.state(), RoutePlanner::Ready);
        QCOMPARE(planner.nextTarget(), QGeoCoordinate(3, 4));
        QCOMPARE(planner.m_calculationLifecycle.scheduler.generation(), 1);
        QCOMPARE(other.value(key).toMap(), saved);
    }
    QCOMPARE(planner.resumePending(), !replace);
    QVERIFY(!planner.guiding());
}

void TrackTargetTest::replanTakenOver_data()
{
    QTest::addColumn<bool>("restore");
    QTest::newRow("accepted-restore") << true;
    QTest::newRow("new-router") << false;
}

void TrackTargetTest::replanTakenOver()
{
    QFETCH(bool, restore);
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath("takeover.ini"), QSettings::IniFormat);
    const auto key = QStringLiteral("navigation/activeRoute");
    const QVariantMap saved{{"profile", RouteProvider::aircraftProfile}, {"destination", QPointF(2, 1)}};
    settings.setValue(key, saved);
    RoutePlanner planner;
    planner.setSettings(settings);
    planner.m_state = RoutePlanner::Ready;
    planner.m_planning.targets.m_destinationSet = true;
    planner.m_planning.targets.m_start = {0, 0};
    planner.m_planning.targets.m_end = {4, 3};
    QSignalSpy started(&planner, &RoutePlanner::guidanceStarted);
    bool reloaded = false;
    connect(&planner, &RoutePlanner::resumePendingChanged, this, [&] {
        if (reloaded)
            return;
        reloaded = true;
        planner.setSettings(settings);
        if (restore)
            planner.restoreNavigation(nullptr, QGeoPositionInfo(QGeoCoordinate(0, 0), QDateTime::currentDateTimeUtc()));
        else
            planner.setProfile("car");
    });
    planner.setProfile(RouteProvider::aircraftProfile);
    QVERIFY(reloaded);
    QTRY_VERIFY(!planner.m_calculationLifecycle.scheduler.busy());
    QCOMPARE(planner.m_calculationLifecycle.scheduler.generation(), 1);
    QCOMPARE(planner.guiding(), restore);
    QCOMPARE(planner.resumePending(), !restore);
    if (restore) {
        QCOMPARE(planner.profile(), RouteProvider::aircraftProfile);
        QCOMPARE(planner.state(), RoutePlanner::Ready);
        QCOMPARE(planner.nextTarget(), QGeoCoordinate(1, 2));
        QCOMPARE(started.count(), 1);
        QCOMPARE(settings.value(key).toMap().value("destination").toPointF(), QPointF(2, 1));
    } else {
        QCOMPARE(planner.profile(), "car");
        QCOMPARE(planner.state(), RoutePlanner::Failed); // No road maps installed.
        QCOMPARE(started.count(), 0);
        QCOMPARE(settings.value(key).toMap(), saved);
    }
}

void TrackTargetTest::queuedLiveReplan_data()
{
    QTest::addColumn<QString>("action");
    for (const auto *name : {"busy-stop", "busy-reload", "reset-stop", "reset-reload", "reset-clear"})
        QTest::newRow(name) << QString::fromLatin1(name);
}

void TrackTargetTest::queuedLiveReplan()
{
    QFETCH(QString, action);
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath("live.ini"), QSettings::IniFormat);
    const auto key = QStringLiteral("navigation/activeRoute");
    const QVariantMap saved{{"profile", RouteProvider::aircraftProfile}, {"destination", QPointF(2, 1)}};
    RoutePlanner planner;
    planner.setProfile(RouteProvider::aircraftProfile);
    planner.beginTo({4, 3}, QGeoPositionInfo(QGeoCoordinate(0, 0), QDateTime::currentDateTimeUtc()));
    planner.m_calculationLifecycle.scheduler.waitForFinished();
    settings.setValue(key, saved);
    planner.setSettings(settings);
    planner.setProfile("car");
    planner.setProfile(RouteProvider::aircraftProfile);
    QVERIFY(planner.m_calculationLifecycle.scheduler.busy());
    QCOMPARE(planner.m_calculationLifecycle.scheduler.generation(), 1);
    QStringList events;
    const auto interrupt = [&] {
        events << "interrupt";
        QCOMPARE(planner.m_calculationLifecycle.scheduler.busy(), action.startsWith("busy"));
        QCOMPARE(planner.m_calculationLifecycle.scheduler.generation(), 1);
        if (action.endsWith("reload"))
            planner.setSettings(settings);
        else if (action.endsWith("stop"))
            planner.stopGuidance();
        else
            planner.clear();
        events << "returned";
    };
    connect(&planner, &RoutePlanner::resumePendingChanged, this, [&] {
        if (events.isEmpty())
            interrupt();
    });
    connect(&planner.m_calculationLifecycle.scheduler, &RouteCalculationScheduler::replacementRequested, this, [&] { events << "replacement"; });
    connect(&planner, &RoutePlanner::routeCalculationSucceeded, this, [&] { events << "success"; });
    QSignalSpy started(&planner, &RoutePlanner::guidanceStarted);
    if (action.startsWith("busy"))
        interrupt();
    QTRY_VERIFY(!planner.m_calculationLifecycle.scheduler.busy());
    const bool clear = action.endsWith("clear");
    QStringList expected{"interrupt", "returned", "replacement"};
    if (!clear)
        expected << "success";
    QCOMPARE(events, expected);
    QCOMPARE(planner.m_calculationLifecycle.scheduler.generation(), clear ? 1 : 2);
    QCOMPARE(planner.state(), clear ? RoutePlanner::Idle : RoutePlanner::Ready);
    QCOMPARE(planner.nextTarget(), clear ? QGeoCoordinate() : QGeoCoordinate(3, 4));
    QCOMPARE(started.count(), 0);
    QVERIFY(!planner.guiding());
    QCOMPARE(planner.resumePending(), action.endsWith("reload"));
    QCOMPARE(settings.contains(key), planner.resumePending());
    if (planner.resumePending())
        QCOMPARE(settings.value(key).toMap(), saved);
}

void TrackTargetTest::queuedRecovery_data()
{
    QTest::addColumn<QString>("action");
    for (const auto *name : {"stop", "reload", "resume"})
        QTest::newRow(name) << QString::fromLatin1(name);
}

void TrackTargetTest::queuedRecovery()
{
    QFETCH(QString, action);
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath("queued.ini"), QSettings::IniFormat);
    const auto key = QStringLiteral("navigation/activeRoute");
    const QVariantMap saved{{"profile", RouteProvider::aircraftProfile}, {"destination", QPointF(2, 1)}};
    const QGeoPositionInfo fix(QGeoCoordinate(0, 0), QDateTime::currentDateTimeUtc());
    RoutePlanner planner;
    planner.setProfile(RouteProvider::aircraftProfile);
    planner.beginTo({4, 3}, fix);
    planner.m_calculationLifecycle.scheduler.waitForFinished();
    settings.setValue(key, saved);
    planner.setSettings(settings);
    planner.restoreNavigation(nullptr, fix);
    QVERIFY(planner.m_calculationLifecycle.scheduler.busy());
    QCOMPARE(planner.m_calculationLifecycle.scheduler.generation(), 1);
    QCOMPARE(planner.state(), RoutePlanner::Calculating);
    QVERIFY(!planner.resumePending());
    QStringList events;
    connect(&planner.m_calculationLifecycle.scheduler, &RouteCalculationScheduler::replacementRequested, this, [&] { events << "replacement"; });
    connect(&planner, &RoutePlanner::routeCalculationSucceeded, this, [&] { events << "success"; });
    connect(&planner, &RoutePlanner::guidanceStarted, this, [&] { events << "guidance"; });
    if (action == "stop")
        planner.stopGuidance();
    else if (action == "reload")
        planner.setSettings(settings);
    QTRY_VERIFY(!planner.m_calculationLifecycle.scheduler.busy());
    const bool resumed = action == "resume";
    if (resumed)
        QCOMPARE(events, (QStringList{"replacement", "success", "guidance"}));
    else
        QVERIFY(events.isEmpty());
    QCOMPARE(planner.m_calculationLifecycle.scheduler.generation(), resumed ? 2 : 1);
    QCOMPARE(planner.state(), resumed ? RoutePlanner::Ready : RoutePlanner::Idle);
    QCOMPARE(planner.nextTarget(), resumed ? QGeoCoordinate(1, 2) : QGeoCoordinate());
    QCOMPARE(planner.guiding(), resumed);
    QCOMPARE(planner.resumePending(), action == "reload");
    QCOMPARE(settings.contains(key), action != "stop");
    if (action == "reload")
        QCOMPARE(settings.value(key).toMap(), saved);
}

void TrackTargetTest::directProfileReplacement_data()
{
    QTest::addColumn<QString>("action");
    for (const auto *name : {"replace", "external", "absent", "nested", "confirm", "invalid",
                             "settings-only", "remove-only", "invalid-only"})
        QTest::newRow(name) << QString::fromLatin1(name);
}

void TrackTargetTest::directProfileReplacement()
{
    QFETCH(QString, action);
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath("direct.ini"), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    QVERIFY(profiles.setAvailable("bicycle", true));
    QVERIFY(profiles.setAvailable("truck", true));
    const auto key = QStringLiteral("routing/selectedApplicationProfile");
    settings.setValue(key, "car");
    RoutePlanner planner;
    planner.setApplicationProfiles(&profiles);
    planner.setSettings(settings);
    if (action == "absent")
        settings.remove(key);
    if (action == "invalid") {
        settings.setValue(key, QVariant());
        QVERIFY(settings.contains(key));
        QVERIFY(!settings.value(key).isValid());
    }
    QStringList events;
    QSignalSpy routers(&planner, &RoutePlanner::profileChanged);
    connect(&planner, &RoutePlanner::selectedApplicationProfileChanged, this, [&] {
        events << planner.selectedApplicationProfile() + ":" + planner.profile();
        if (events.size() != 1)
            return;
        QCOMPARE(settings.value(key).toString(), "bicycle");
        if (!action.endsWith("-only") && action != "confirm")
            planner.beginTo({4, 3}, {});
        if (action == "external" || action == "settings-only")
            settings.setValue(key, "truck");
        if (action == "remove-only")
            settings.remove(key);
        if (action == "invalid-only")
            settings.setValue(key, QVariant());
        if (action == "nested")
            planner.setSelectedApplicationProfile("truck");
        if (action == "confirm")
            planner.setProfile("bicycle");
    });
    planner.setProfile("bicycle");
    if (action == "confirm") {
        QCOMPARE(events, (QStringList{"bicycle:car"}));
        QCOMPARE(planner.selectedApplicationProfile(), "bicycle");
        QCOMPARE(planner.profile(), "bicycle");
        QCOMPARE(routers.count(), 1);
        QCOMPARE(settings.value(key).toString(), "bicycle");
        QCOMPARE(planner.state(), RoutePlanner::Idle);
        return;
    }
    const auto expected = action == "nested" ? QStringLiteral("truck") : QStringLiteral("car");
    QCOMPARE(events, (QStringList{"bicycle:car", expected + ":" + expected}));
    QCOMPARE(planner.selectedApplicationProfile(), expected);
    QCOMPARE(planner.profile(), expected);
    QCOMPARE(routers.count(), action == "nested" ? 1 : 0);
    if (action == "absent" || action == "remove-only")
        QVERIFY(!settings.contains(key));
    else if (action == "invalid" || action == "invalid-only") {
        QVERIFY(settings.contains(key));
        QVERIFY(!settings.value(key).isValid());
    } else {
        const bool external = action == "external" || action == "settings-only";
        QCOMPARE(settings.value(key).toString(), external ? QStringLiteral("truck") : expected);
    }
    if (action.endsWith("-only")) {
        QCOMPARE(planner.state(), RoutePlanner::Idle);
        QVERIFY(!planner.nextTarget().isValid());
        planner.setSettings(settings);
        if (action == "settings-only") {
            QCOMPARE(planner.selectedApplicationProfile(), "truck");
            QCOMPARE(planner.profile(), "truck");
        }
    } else {
        QCOMPARE(planner.state(), RoutePlanner::PickStart);
        QCOMPARE(planner.nextTarget(), QGeoCoordinate(3, 4));
    }
}
