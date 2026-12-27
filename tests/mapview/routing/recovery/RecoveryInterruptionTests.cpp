#include <OsmAndCore/QtExtensions.h>
#include <OsmAndCore/GpxDocument.h>

#include "mapview/routing/TrackTargetTest.h"
#include "routing/RoutePlanner.h"
#include "settings/ApplicationProfiles.h"

#include <QSettings>
#include <QTemporaryDir>
#include <QtTest>

void TrackTargetTest::recoveryAssessmentProfileRoundTrip_data()
{
    QTest::addColumn<bool>("active");
    QTest::addColumn<bool>("onAcceptance");
    QTest::newRow("idle-problem-cleared") << false << false;
    QTest::newRow("idle-accepted") << false << true;
    QTest::newRow("active-problem-cleared") << true << false;
    QTest::newRow("active-accepted") << true << true;
}

void TrackTargetTest::recoveryAssessmentProfileRoundTrip()
{
    QFETCH(bool, active);
    QFETCH(bool, onAcceptance);
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("resume.ini")), QSettings::IniFormat);
    const auto key = QStringLiteral("navigation/activeRoute");
    const QVariantMap saved{{QStringLiteral("profile"), RouteProvider::aircraftProfile},
                            {QStringLiteral("destination"), QPointF(0.02, 0.01)}};
    RoutePlanner planner;
    planner.setProfile(RouteProvider::aircraftProfile);
    const QGeoPositionInfo fix(QGeoCoordinate(0, 0), QDateTime::currentDateTimeUtc());
    if (active) {
        planner.beginTo({0.03, 0.01}, fix);
        QTRY_COMPARE(planner.state(), RoutePlanner::Ready);
    }
    settings.setValue(key, saved);
    planner.setSettings(settings);
    planner.restoreNavigation(nullptr, {});
    QVERIFY(planner.resumePending());
    QCOMPARE(planner.resumeProblem(), QStringLiteral("Waiting for your location."));

    QStringList events;
    bool changed = false;
    connect(&planner, &RoutePlanner::profileChanged, &planner, [&] {
        events.append(QStringLiteral("profile:") + planner.profile());
    });
    connect(&planner, &RoutePlanner::resumePendingChanged, &planner, [&] {
        events.append(planner.resumePending() ? QStringLiteral("pending") : QStringLiteral("accepted"));
        if (!changed && planner.resumeProblem().isEmpty()
            && planner.resumePending() != onAcceptance) {
            changed = true;
            planner.setProfile(QStringLiteral("bicycle"));
            planner.setProfile(RouteProvider::aircraftProfile);
        }
    });
    planner.restoreNavigation(nullptr, fix);
    QVERIFY(changed);
    QVERIFY(events.contains(QStringLiteral("profile:bicycle")));
    QVERIFY(events.contains(QStringLiteral("profile:aircraft")));
    QCOMPARE(planner.profile(), RouteProvider::aircraftProfile);
    QVERIFY(planner.resumePending());
    QCOMPARE(settings.value(key).toMap(), saved);
    planner.restoreNavigation(nullptr, fix);
    QVERIFY(planner.resumePending());
    if (active) {
        QTRY_COMPARE(planner.state(), RoutePlanner::Ready);
        QCOMPARE(planner.accessibilityDestination(), QGeoCoordinate(0.01, 0.03));
    } else {
        QCOMPARE(planner.state(), RoutePlanner::Idle);
    }
    QVERIFY(!planner.guiding());
    QCOMPARE(settings.value(key).toMap(), saved);
    planner.resumeSavedNavigation();
    QTRY_VERIFY(planner.guiding());
    QCOMPARE(planner.nextTarget(), QGeoCoordinate(0.01, 0.02));
}

void TrackTargetTest::recoveryAcceptedSameRouterApplicationProfile()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("resume.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    QVERIFY(profiles.setAvailable(QStringLiteral("aircraft"), true));
    const auto customCar = profiles.createProfile(QStringLiteral("car"), QStringLiteral("Custom car"));
    QVERIFY(!customCar.isEmpty());
    RoutePlanner planner;
    planner.setApplicationProfiles(&profiles);
    planner.setSelectedApplicationProfile(QStringLiteral("car"));
    QCOMPARE(planner.profile(), QStringLiteral("car"));
    settings.setValue(QStringLiteral("navigation/activeRoute"),
                      QVariantMap{{QStringLiteral("profile"), RouteProvider::aircraftProfile},
                                  {QStringLiteral("destination"), QPointF(0.02, 0.01)}});
    planner.setSettings(settings);
    QStringList events;
    bool changed = false;
    connect(&planner, &RoutePlanner::selectedApplicationProfileChanged, &planner, [&] {
        events.append(QStringLiteral("selection:") + planner.selectedApplicationProfile());
    });
    connect(&planner, &RoutePlanner::resumePendingChanged, &planner, [&] {
        events.append(QStringLiteral("accepted"));
        if (!changed && !planner.resumePending()) {
            changed = true;
            planner.setSelectedApplicationProfile(customCar);
        }
    });
    planner.restoreNavigation(nullptr, QGeoPositionInfo(QGeoCoordinate(0, 0), QDateTime::currentDateTimeUtc()));
    QVERIFY(changed);
    QCOMPARE(planner.selectedApplicationProfile(), customCar);
    QCOMPARE(planner.profile(), QStringLiteral("car"));
    QCOMPARE(planner.state(), RoutePlanner::Idle);
    QVERIFY(planner.resumePending());
    QVERIFY(settings.contains(QStringLiteral("navigation/activeRoute")));
    QVERIFY(!events.contains(QStringLiteral("selection:aircraft")));
}

void TrackTargetTest::recoveryProfileConfirmation_data()
{
    QTest::addColumn<QString>("choice");
    QTest::newRow("current-router") << QStringLiteral("router");
    QTest::newRow("current-application-id") << QStringLiteral("application");
    QTest::newRow("unchanged-availability") << QStringLiteral("automatic");
    QTest::newRow("replace-during-interruption") << QStringLiteral("replace");
}

void TrackTargetTest::recoveryProfileConfirmation()
{
    QFETCH(QString, choice);
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath("selection.ini"), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    QVERIFY(profiles.setAvailable("aircraft", true));
    const auto key = QStringLiteral("navigation/activeRoute");
    const QVariantMap saved{{"profile", RouteProvider::aircraftProfile}, {"destination", QPointF(2, 1)}};
    settings.setValue(key, saved);
    RoutePlanner planner;
    planner.setApplicationProfiles(&profiles);
    planner.setSelectedApplicationProfile("car");
    planner.setSettings(settings);
    QCOMPARE(planner.profile(), "car");
    QCOMPARE(planner.selectedApplicationProfile(), "car");
    QSignalSpy routers(&planner, &RoutePlanner::profileChanged);
    QSignalSpy selections(&planner, &RoutePlanner::selectedApplicationProfileChanged);
    const QGeoPositionInfo fix(QGeoCoordinate(0, 0), QDateTime::currentDateTimeUtc());
    bool accepted = false;
    bool replaced = false;
    connect(&planner, &RoutePlanner::resumePendingChanged, this, [&] {
        if (!accepted && !planner.resumePending()) {
            accepted = true;
            if (choice == "router")
                planner.setProfile("car");
            else if (choice == "application")
                planner.setSelectedApplicationProfile("car");
            else if (choice == "automatic")
                planner.reconcileApplicationRoutingProfile("car");
            else
                planner.setProfile("bicycle");
        } else if (choice == "replace" && planner.resumePending() && !replaced) {
            replaced = true;
            planner.beginTo({4, 3}, {});
        }
    });
    planner.restoreNavigation(nullptr, fix);
    QVERIFY(accepted);
    if (choice == "automatic") {
        QTRY_VERIFY(planner.guiding());
        QCOMPARE(planner.nextTarget(), QGeoCoordinate(1, 2));
        return;
    }
    QCOMPARE(routers.count(), 0);
    QCOMPARE(selections.count(), 0);
    QCOMPARE(planner.profile(), "car");
    QCOMPARE(planner.selectedApplicationProfile(), "car");
    QVERIFY(!planner.guiding());
    if (choice == "replace") {
        QVERIFY(replaced);
        QCOMPARE(planner.state(), RoutePlanner::PickStart);
        QCOMPARE(planner.nextTarget(), QGeoCoordinate(3, 4));
        QVERIFY(!planner.resumePending());
        QVERIFY(!settings.contains(key));
        return;
    }
    planner.restoreNavigation(nullptr, fix);
    QVERIFY(planner.resumePending());
    QCOMPARE(planner.state(), RoutePlanner::Idle);
    QCOMPARE(settings.value(key).toMap(), saved);
    planner.resumeSavedNavigation();
    QTRY_VERIFY(planner.guiding());
    QCOMPARE(planner.profile(), RouteProvider::aircraftProfile);
    QCOMPARE(planner.nextTarget(), QGeoCoordinate(1, 2));
}

void TrackTargetTest::recoveryApplicationChoice_data()
{
    QTest::addColumn<QString>("action");
    for (const auto *name : {"commit", "replace", "reload", "external", "disable", "select", "delete",
                             "supersede", "confirm", "veto"})
        QTest::newRow(name) << QString::fromLatin1(name);
}

void TrackTargetTest::recoveryApplicationChoice()
{
    QFETCH(QString, action);
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath("application.ini"), QSettings::IniFormat);
    QSettings other(directory.filePath("replacement.ini"), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    QVERIFY(profiles.setAvailable("bicycle", true));
    QVERIFY(profiles.setAvailable("truck", true));
    const auto selection = QStringLiteral("routing/selectedApplicationProfile");
    const auto route = QStringLiteral("navigation/activeRoute");
    const QVariantMap saved{{"profile", RouteProvider::aircraftProfile}, {"destination", QPointF(2, 1)}};
    settings.setValue(selection, "car");
    settings.setValue(route, saved);
    other.setValue(selection, "truck");
    other.setValue(route, saved);
    QPointer<RoutePlanner> planner = new RoutePlanner(this);
    planner->setApplicationProfiles(&profiles);
    planner->setSettings(settings);
    QStringList events;
    const auto record = [&](const QString &event) {
        events << event + ":" + planner->selectedApplicationProfile() + ":" + planner->profile();
    };
    connect(planner, &RoutePlanner::profileChanged, this, [&] {
        record("router");
        if (action == "supersede" && planner->profile() == "bicycle")
            planner->setSelectedApplicationProfile("truck");
        if (action == "confirm")
            planner->setSelectedApplicationProfile("bicycle");
    });
    connect(planner, &RoutePlanner::selectedApplicationProfileChanged, this, [&] { record("id"); });
    bool accepted = false;
    bool interrupted = false;
    connect(planner, &RoutePlanner::resumePendingChanged, this, [&] {
        if (!accepted && !planner->resumePending()) {
            accepted = true;
            planner->setSelectedApplicationProfile("bicycle");
        } else if (accepted && !interrupted && planner->resumePending()) {
            interrupted = true;
            QCOMPARE(planner->selectedApplicationProfile(), "car");
            QCOMPARE(planner->profile(), "car");
            QCOMPARE(settings.value(selection).toString(), "car");
            QVERIFY(events.isEmpty());
            if (action == "replace")
                planner->beginTo({4, 3}, {});
            else if (action == "reload")
                planner->setSettings(other);
            else if (action == "external")
                settings.setValue(selection, "truck");
            else if (action == "disable")
                QVERIFY(profiles.setAvailable("bicycle", false));
            else if (action == "select")
                planner->setSelectedApplicationProfile("truck");
            else if (action == "veto")
                planner->setSelectedApplicationProfile("car");
            else if (action == "delete")
                delete planner.data();
        }
    });
    planner->restoreNavigation(nullptr, QGeoPositionInfo(QGeoCoordinate(0, 0), QDateTime::currentDateTimeUtc()));
    QVERIFY(accepted);
    QVERIFY(interrupted);
    const auto expected = action == "commit" || action == "confirm" ? QStringLiteral("bicycle")
        : action == "reload" || action == "select" || action == "supersede" ? QStringLiteral("truck") : QStringLiteral("car");
    QCOMPARE(settings.value(selection).toString(), action == "external" ? QStringLiteral("truck")
             : action == "reload" ? QStringLiteral("car") : expected);
    QCOMPARE(other.value(selection).toString(), "truck");
    QCOMPARE(other.value(route).toMap(), saved);
    if (expected == "car")
        QVERIFY(events.isEmpty());
    else if (action == "supersede")
        QCOMPARE(events, (QStringList{"router:bicycle:bicycle", "router:truck:truck", "id:truck:truck"}));
    else
        QCOMPARE(events, (QStringList{"router:" + expected + ":" + expected, "id:" + expected + ":" + expected}));
    if (action == "delete") {
        QVERIFY(!planner);
        QCOMPARE(settings.value(route).toMap(), saved);
        return;
    }
    QCOMPARE(planner->profile(), expected);
    QCOMPARE(planner->selectedApplicationProfile(), expected);
    QVERIFY(!planner->guiding());
    if (action == "replace") {
        QCOMPARE(planner->state(), RoutePlanner::PickStart);
        QCOMPARE(planner->nextTarget(), QGeoCoordinate(3, 4));
        QVERIFY(!planner->resumePending());
        QVERIFY(!settings.contains(route));
    } else {
        QCOMPARE(planner->state(), RoutePlanner::Idle);
        QVERIFY(planner->resumePending());
        QCOMPARE(settings.value(route).toMap(), saved);
    }
    delete planner.data();
}

void TrackTargetTest::recoveryCommittedProfile_data()
{
    QTest::addColumn<QString>("action");
    for (const auto *name : {"confirm", "alias", "restore-confirm", "restore-stop",
                             "reload", "restore-reload", "reload-same", "restore-reload-same"})
        QTest::newRow(name) << QString::fromLatin1(name);
}

void TrackTargetTest::recoveryCommittedProfile()
{
    QFETCH(QString, action);
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath("committed.ini"), QSettings::IniFormat);
    QSettings other(directory.filePath("other.ini"), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    QVERIFY(profiles.setAvailable("aircraft", true));
    const auto alias = profiles.createProfile("aircraft", "Custom aircraft");
    QVERIFY(!alias.isEmpty());
    const auto key = QStringLiteral("navigation/activeRoute");
    const auto preference = QStringLiteral("routing/selectedApplicationProfile");
    const QVariantMap saved{{"profile", RouteProvider::aircraftProfile}, {"destination", QPointF(2, 1)}};
    settings.setValue(key, saved);
    settings.setValue(preference, "car");
    other.setValue(preference, "aircraft");
    other.setValue(key, saved);
    RoutePlanner planner;
    planner.setApplicationProfiles(&profiles);
    planner.setSettings(settings);
    const bool restoring = action.startsWith("restore-");
    if (!restoring) {
        // A live route being replanned must not consume the pending journey.
        planner.m_state = RoutePlanner::Ready;
        planner.m_planning.targets.m_destinationSet = true;
        planner.m_planning.targets.m_start = {0, 0};
        planner.m_planning.targets.m_end = {4, 3};
    }
    const auto chosen = action == "alias" ? alias : QStringLiteral("aircraft");
    QStringList events;
    connect(&planner, &RoutePlanner::profileChanged, this, [&] {
        events << "router:" + planner.profile();
        if (action.contains("reload")) {
            events << "reload";
            planner.setSettings(action.endsWith("-same") ? settings : other);
            events << "returned";
        } else if (action == "restore-stop")
            planner.stopGuidance();
        else
            planner.setSelectedApplicationProfile(chosen);
    });
    connect(&planner, &RoutePlanner::selectedApplicationProfileChanged, this, [&] {
        events << "id:" + planner.selectedApplicationProfile();
    });
    bool accepted = false;
    connect(&planner, &RoutePlanner::resumePendingChanged, this, [&] {
        if (!accepted && !planner.resumePending()) {
            accepted = true;
            if (!restoring)
                planner.setSelectedApplicationProfile("aircraft");
        }
    });
    planner.restoreNavigation(nullptr, QGeoPositionInfo(QGeoCoordinate(0, 0), QDateTime::currentDateTimeUtc()));
    QVERIFY(accepted);
    if (action.contains("reload"))
        QCOMPARE(events, (QStringList{"router:aircraft", "reload", "id:aircraft", "returned"}));
    else
        QCOMPARE(events, (QStringList{"router:aircraft", "id:" + chosen}));
    QCOMPARE(other.value(key).toMap(), saved);
    QCOMPARE(other.value(preference).toString(), "aircraft");
    QCOMPARE(planner.profile(), "aircraft");
    QCOMPARE(planner.selectedApplicationProfile(), chosen);
    QCOMPARE(settings.value(preference).toString(), chosen);
    if (restoring) {
        QCOMPARE(planner.state(), RoutePlanner::Idle);
        QVERIFY(!planner.nextTarget().isValid());
        QCOMPARE(planner.m_calculationLifecycle.scheduler.generation(), 0);
    } else {
        QTRY_COMPARE(planner.state(), RoutePlanner::Ready);
        QCOMPARE(planner.m_calculationLifecycle.scheduler.generation(), 1);
        QCOMPARE(planner.nextTarget(), QGeoCoordinate(3, 4));
    }
    QVERIFY(!planner.guiding());
    QCOMPARE(planner.resumePending(), action != "restore-stop");
    if (action == "restore-stop")
        QVERIFY(!settings.contains(key));
    else
        QCOMPARE(settings.value(key).toMap(), saved);
}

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

void TrackTargetTest::recoveryDelayedResult_data()
{
    QTest::addColumn<QString>("action");
    for (const auto *name : {"stop", "reload", "edit", "override", "replace"})
        QTest::newRow(name) << QString::fromLatin1(name);
}

void TrackTargetTest::recoveryDelayedResult()
{
    QFETCH(QString, action);
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath("delayed.ini"), QSettings::IniFormat);
    const auto key = QStringLiteral("navigation/activeRoute");
    const QVariantMap saved{{"profile", RouteProvider::aircraftProfile}, {"destination", QPointF(2, 1)}};
    const QVariantMap edited{{"profile", RouteProvider::aircraftProfile}, {"destination", QPointF(6, 5)}};
    settings.setValue(key, saved);
    RoutePlanner planner;
    planner.setSettings(settings);
    QSignalSpy started(&planner, &RoutePlanner::guidanceStarted);
    QSignalSpy successes(&planner, &RoutePlanner::routeCalculationSucceeded);
    const QGeoPositionInfo fix(QGeoCoordinate(0, 0), QDateTime::currentDateTimeUtc());
    planner.restoreNavigation(nullptr, fix);
    QCOMPARE(planner.state(), RoutePlanner::Calculating);
    // Finish the worker without delivering its queued completion to the planner.
    planner.m_calculationLifecycle.scheduler.waitForFinished();
    QVERIFY(planner.m_calculationLifecycle.scheduler.busy());
    if (action == "stop")
        planner.stopGuidance();
    else if (action == "reload")
        planner.setSettings(settings);
    else if (action == "edit")
        settings.setValue(key, edited);
    else if (action == "override")
        planner.setProfile("car");
    else
        planner.beginTo({4, 3}, fix);
    QTRY_VERIFY(!planner.m_calculationLifecycle.scheduler.busy());
    QCOMPARE(started.count(), 0);
    QVERIFY(!planner.guiding());
    QCOMPARE(successes.count(), action == "replace" ? 1 : 0);
    if (action == "replace") {
        QCOMPARE(planner.state(), RoutePlanner::Ready);
        QCOMPARE(planner.nextTarget(), QGeoCoordinate(3, 4));
    } else {
        QCOMPARE(planner.state(), RoutePlanner::Idle);
        QVERIFY(!planner.nextTarget().isValid());
    }
    if (action == "replace" || action == "stop") {
        QVERIFY(!planner.resumePending());
        QVERIFY(!settings.contains(key));
    } else {
        QVERIFY(planner.resumePending());
        QCOMPARE(settings.value(key).toMap(), action == "edit" ? edited : saved);
    }
}

void TrackTargetTest::recoveryCalculationFailure_data()
{
    QTest::addColumn<QString>("action");
    for (const auto *name : {"failure", "state-edit", "route-edit", "state-reload", "route-reload"})
        QTest::newRow(name) << QString::fromLatin1(name);
}

void TrackTargetTest::recoveryCalculationFailure()
{
    QFETCH(QString, action);
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings original(directory.filePath("original.ini"), QSettings::IniFormat);
    QSettings replacement(directory.filePath("replacement.ini"), QSettings::IniFormat);
    const auto key = QStringLiteral("navigation/activeRoute");
    const QVariantMap saved{{"profile", RouteProvider::aircraftProfile}, {"destination", QPointF(2, 1)}};
    const QVariantMap edited{{"profile", RouteProvider::aircraftProfile}, {"destination", QPointF(6, 5)}};
    original.setValue(key, saved);
    replacement.setValue(key, edited);
    RoutePlanner planner;
    planner.setSettings(original);
    const QGeoPositionInfo fix(QGeoCoordinate(0, 0), QDateTime::currentDateTimeUtc());
    planner.restoreNavigation(nullptr, fix);
    QCOMPARE(planner.state(), RoutePlanner::Calculating);
    planner.m_calculationLifecycle.scheduler.waitForFinished();
    planner.m_calculationLifecycle.scheduler.discardCurrent();

    bool replaced = false;
    const auto interrupt = [&](const QString &boundary) {
        if (replaced || !action.startsWith(boundary))
            return;
        replaced = true;
        if (action.endsWith("edit"))
            original.setValue(key, edited);
        else
            planner.setSettings(replacement);
    };
    connect(&planner, &RoutePlanner::stateChanged, this, [&] {
        if (planner.state() == RoutePlanner::Failed)
            interrupt("state");
    });
    connect(&planner, &RoutePlanner::routeChanged, this, [&] {
        if (planner.state() == RoutePlanner::Failed)
            interrupt("route");
    });
    QSignalSpy started(&planner, &RoutePlanner::guidanceStarted);
    RouteProvider::Route failure;
    failure.error = QStringLiteral("calculation failed");
    planner.acceptCalculationResult(failure);
    QCOMPARE(replaced, action != "failure");
    QVERIFY(!planner.guiding());
    QCOMPARE(started.count(), 0);
    QVERIFY(planner.resumePending());
    if (action == "failure") {
        QCOMPARE(planner.state(), RoutePlanner::Failed);
        QCOMPARE(planner.resumeProblem(), QStringLiteral("calculation failed"));
        QCOMPARE(original.value(key).toMap(), saved);
        planner.restoreNavigation(nullptr, fix);
        QCOMPARE(planner.state(), RoutePlanner::Failed);
        QVERIFY(planner.resumePending());
        QVERIFY(planner.resumeProblem().isEmpty());
    } else {
        QCOMPARE(planner.state(), RoutePlanner::Idle);
        QVERIFY(planner.resumeProblem().isEmpty());
        QCOMPARE(original.value(key).toMap(), action.endsWith("edit") ? edited : saved);
        QCOMPARE(replacement.value(key).toMap(), edited);
    }
}

void TrackTargetTest::recoverySuperseded_data()
{
    QTest::addColumn<QString>("boundary");
    QTest::addColumn<QString>("action");
    for (const auto *stage : {"accepted", "reset", "profile", "stops", "calculating", "ready", "speech"}) {
        for (const auto *action : {"reload", "replace", "edit", "stop", "delete"}) {
            QTest::newRow((QByteArray(stage) + "-" + action).constData())
                << QString::fromLatin1(stage) << QString::fromLatin1(action);
        }
    }
}

void TrackTargetTest::recoverySuperseded()
{
    QFETCH(QString, boundary);
    QFETCH(QString, action);
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath("recovery.ini"), QSettings::IniFormat);
    const auto key = QStringLiteral("navigation/activeRoute");
    const QVariantMap saved{{"profile", RouteProvider::aircraftProfile}, {"destination", QPointF(2, 1)}};
    const QVariantMap edited{{"profile", RouteProvider::aircraftProfile}, {"destination", QPointF(6, 5)}};
    settings.setValue(key, saved);
    QPointer<RoutePlanner> planner = new RoutePlanner;
    planner->setSettings(settings);
    const QGeoPositionInfo fix(QGeoCoordinate(0, 0), QDateTime::currentDateTimeUtc());
    bool interrupted = false;
    int starts = 0;
    auto interrupt = [&](const QString &stage) {
        if (interrupted || stage != boundary)
            return;
        interrupted = true;
        if (action == "delete")
            delete planner.data();
        else if (action == "reload")
            planner->setSettings(settings);
        else if (action == "edit")
            settings.setValue(key, edited);
        else if (action == "stop")
            planner->stopGuidance();
        else {
            planner->setProfile(RouteProvider::aircraftProfile);
            planner->beginTo({4, 3}, fix);
        }
    };
    connect(planner, &RoutePlanner::guidanceStarted, this, [&] { ++starts; });
    connect(planner, &RoutePlanner::resumePendingChanged, this, [&] { interrupt("accepted"); });
    connect(planner, &RoutePlanner::routeChanged, this, [&] { interrupt("reset"); });
    connect(planner, &RoutePlanner::profileChanged, this, [&] { interrupt("profile"); });
    connect(planner, &RoutePlanner::stopsChanged, this, [&] { interrupt("stops"); });
    connect(planner, &RoutePlanner::stateChanged, this, [&] {
        if (planner->state() == RoutePlanner::Calculating)
            interrupt("calculating");
        else if (planner->state() == RoutePlanner::Ready)
            interrupt("ready");
    });
    connect(planner, &RoutePlanner::stopSpeaking, this, [&] { interrupt("speech"); });
    planner->restoreNavigation(nullptr, fix);
    QTRY_VERIFY(interrupted);
    if (action == "delete") {
        QVERIFY(!planner);
        return;
    }
    if (action == "replace") {
        QTRY_COMPARE(planner->state(), RoutePlanner::Ready);
        QCOMPARE(planner->nextTarget(), QGeoCoordinate(3, 4));
    }
    if (action == "reload" || action == "edit") {
        QCOMPARE(planner->state(), RoutePlanner::Idle);
        QVERIFY(planner->resumePending());
        QCOMPARE(settings.value(key).toMap(), action == "edit" ? edited : saved);
    } else {
        QVERIFY(!planner->resumePending());
        QVERIFY(!settings.contains(key));
    }
    if (action == "stop" && boundary != "ready" && boundary != "speech") {
        QCOMPARE(planner->state(), RoutePlanner::Idle);
        QVERIFY(!planner->nextTarget().isValid());
    }
    QVERIFY(!planner->guiding());
    QCOMPARE(starts, 0);
    delete planner.data();
}

void TrackTargetTest::settingsObserverDeletion_data()
{
    QTest::addColumn<QString>("stage");
    for (const auto *name : {"profile", "selection", "resume", "voice", "track"})
        QTest::newRow(name) << QString::fromLatin1(name);
}

void TrackTargetTest::settingsObserverDeletion()
{
    QFETCH(QString, stage);
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath("settings.ini"), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    QPointer<RoutePlanner> planner = new RoutePlanner;
    planner->setApplicationProfiles(&profiles);
    planner->setSelectedApplicationProfile("car");
    settings.setValue("routing/selectedApplicationProfile", "bicycle");
    auto destroy = [&](const QString &signal) {
        if (stage == signal)
            delete planner.data();
    };
    connect(planner, &RoutePlanner::profileChanged, this, [&] { destroy("profile"); });
    connect(planner, &RoutePlanner::selectedApplicationProfileChanged, this, [&] { destroy("selection"); });
    connect(planner, &RoutePlanner::resumePendingChanged, this, [&] { destroy("resume"); });
    connect(planner, &RoutePlanner::voiceMutedChanged, this, [&] { destroy("voice"); });
    connect(planner, &RoutePlanner::trackFromBeginningChanged, this, [&] { destroy("track"); });
    planner->setSettings(settings);
    QVERIFY(!planner);
}
