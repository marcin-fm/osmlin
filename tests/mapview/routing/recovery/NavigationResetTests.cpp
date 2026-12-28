#include <OsmAndCore/QtExtensions.h>
#include <OsmAndCore/GpxDocument.h>

#include "mapview/routing/progress/StopProgressTestAccess.h"
#include "mapview/routing/TrackTargetTest.h"
#include "routing/RoutePlanner.h"

#include <QSettings>
#include <QTemporaryDir>
#include <QtTest>

void TrackTargetTest::clearReentryBoundaries_data()
{
    QTest::addColumn<int>("boundary");
    QTest::addColumn<int>("action");
    const char *names[] = {"draft-stops", "draft-endpoints", "resume", "track-selection",
                           "track", "stops", "state", "route"};
    const char *actions[] = {"clear", "replacement", "deletion"};
    for (int boundary = 0; boundary < 8; ++boundary)
        for (int action = 0; action < 3; ++action)
            QTest::newRow((QByteArray(names[boundary]) + "-" + actions[action]).constData())
                << boundary << action;
}

void TrackTargetTest::clearReentryBoundaries()
{
    QFETCH(int, boundary);
    QFETCH(int, action);
    QPointer<RoutePlanner> planner = new RoutePlanner;
    planner->m_profileTransaction.m_router = RouteProvider::aircraftProfile;
    planner->m_state = RoutePlanner::Ready;
    planner->m_planning.targets.m_destinationSet = true;
    planner->m_planning.targets.m_stops = {{1, 1}};
    planner->trackFollowingState().setSelection({std::make_shared<OsmAnd::GpxDocument>(), 0, -1, false});
    planner->beginStopEdit();
    bool entered = false;
    bool nested = false;
    bool returned = false;
    QStringList afterNested;
    auto callback = [&] {
        if (entered)
            return;
        entered = true;
        nested = true;
        if (action == 2) {
            delete planner.data();
        } else if (action == 0) {
            planner->clear();
        } else {
            const QGeoPositionInfo fix(QGeoCoordinate(0, 0), QDateTime::currentDateTimeUtc());
            planner->beginTo({3, 4}, fix);
        }
        nested = false;
        returned = true;
    };
    using Signal = void (RoutePlanner::*)();
    const Signal boundaries[] = {&RoutePlanner::draftStopsChanged, &RoutePlanner::draftEndpointsChanged,
        &RoutePlanner::resumePendingChanged, &RoutePlanner::trackSelectionChanged,
        &RoutePlanner::trackChanged, &RoutePlanner::stopsChanged,
        &RoutePlanner::stateChanged, &RoutePlanner::routeChanged};
    connect(planner, boundaries[boundary], this, callback);
    for (int i = 0; i < 8; ++i)
        connect(planner, boundaries[i], this, [&, i] {
            if (returned && !nested)
                afterNested << QString::number(i);
        });
    connect(planner, &RoutePlanner::nextTargetChanged, this, [&] {
        if (returned && !nested)
            afterNested << QStringLiteral("target");
    });
    planner->clear();
    QVERIFY(entered);
    if (action == 2) {
        QVERIFY(!planner);
        return;
    }
    QCOMPARE(afterNested, QStringList{QString::number(boundary)});
    if (action == 0) {
        QCOMPARE(planner->state(), RoutePlanner::Idle);
    } else {
        QTRY_COMPARE(planner->state(), RoutePlanner::Ready);
        QCOMPARE(planner->nextTarget(), QGeoCoordinate(4, 3));
    }
    delete planner.data();
}

void TrackTargetTest::stopOwnsFailedRetryDuringArrivalDismissal()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath("stop.ini"), QSettings::IniFormat);
    const auto key = QStringLiteral("navigation/activeRoute");
    settings.setValue(key, QVariantMap{{"profile", "invalid"}});
    RoutePlanner planner;
    planner.setSettings(settings);
    planner.m_calculationLifecycle.arrival.setPending(true);
    planner.m_state = RoutePlanner::Ready;
    planner.m_calculationLifecycle.finishInitialization(false);
    planner.m_presentation.setGuidance(QStringLiteral("turn"));
    planner.m_presentation.setNavigation({{"remaining", 12}});
    planner.m_planning.targets.m_stops = {{1, 1}, {2, 2}};
    StopProgressTestAccess::setPassed(planner.m_progressSession, 1);
    bool dismissed = false;
    connect(&planner, &RoutePlanner::arrivalPendingChanged, this, [&] {
        dismissed = true;
        planner.restoreNavigation(nullptr, {});
        QVERIFY(!planner.guiding());
        QVERIFY(!planner.resumePending());
        QVERIFY(planner.m_presentation.guidance().isEmpty());
        QVERIFY(planner.m_presentation.navigation().isEmpty());
        QCOMPARE(planner.stops(), QList<QPointF>{QPointF(2, 2)});
    });
    planner.stopGuidance();
    QVERIFY(dismissed);
    QVERIFY(!settings.contains(key));
    QVERIFY(planner.resumeProblem().isEmpty());
    QCOMPARE(planner.state(), RoutePlanner::Ready);
}

void TrackTargetTest::clearCommitsBeforeNestedDraft()
{
    RoutePlanner planner;
    planner.m_state = RoutePlanner::Ready;
    planner.m_calculationLifecycle.finishInitialization(false);
    planner.m_planning.targets.m_destinationSet = true;
    planner.m_planning.targets.m_stops = {{1, 1}, {2, 2}};
    StopProgressTestAccess::setPassed(planner.m_progressSession, 1);
    connect(&planner, &RoutePlanner::resumePendingChanged, this, [&] { planner.beginStopEdit(); });
    planner.clear();
    QVERIFY(planner.m_planning.draft.active());
    QVERIFY(!planner.guiding());
    QCOMPARE(planner.m_progressSession.passed(), 0);
    QVERIFY(planner.stops().isEmpty());
    QVERIFY(planner.m_planning.draft.stops().isEmpty());
    QVERIFY(!planner.m_planning.targets.m_destinationSet);
    QCOMPARE(planner.state(), RoutePlanner::Idle);
}

void TrackTargetTest::clearCalculationWithResidualGuidance()
{
    for (bool resuming : {false, true}) {
        RoutePlanner planner;
        planner.m_state = RoutePlanner::Calculating;
        if (resuming)
            planner.m_calculationLifecycle.restoreGuidance(false);
        planner.m_presentation.setGuidance(QStringLiteral("turn"));
        QStringList events;
        connect(&planner, &RoutePlanner::resumePendingChanged, this, [&] { events << "resume"; });
        connect(&planner, &RoutePlanner::stateChanged, this, [&] { events << "state"; });
        connect(&planner, &RoutePlanner::stopSpeaking, this, [&] { events << "stop"; });
        connect(&planner, &RoutePlanner::guidanceChanged, this, [&] { events << "guidance"; });
        connect(&planner, &RoutePlanner::routeChanged, this, [&] { events << "route"; });
        planner.clear();
        QCOMPARE(planner.state(), RoutePlanner::Idle);
        QVERIFY(planner.guidance().isEmpty());
        QCOMPARE(events, resuming ? QStringList({"resume", "state", "stop", "guidance", "route"})
                                  : QStringList({"resume", "stop", "guidance", "state", "route"}));
    }
}

void TrackTargetTest::stopDuringGuidanceRetarget_data()
{
    QTest::addColumn<bool>("paused");
    QTest::newRow("active") << false;
    QTest::newRow("paused") << true;
}

void TrackTargetTest::stopDuringGuidanceRetarget()
{
    QFETCH(bool, paused);
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath("retarget.ini"), QSettings::IniFormat);
    const auto key = QStringLiteral("navigation/activeRoute");
    const QGeoPositionInfo fix(QGeoCoordinate(0, 0), QDateTime::currentDateTimeUtc());
    RoutePlanner planner;
    planner.setSettings(settings);
    planner.setProfile(RouteProvider::aircraftProfile);
    planner.beginTo({2, 1}, fix);
    QTRY_COMPARE(planner.state(), RoutePlanner::Ready);
    planner.startGuidance();
    planner.updatePosition(fix);
    if (paused)
        planner.pauseGuidance();
    QVERIFY(settings.contains(key));
    const auto generation = planner.m_calculationLifecycle.scheduler.generation();
    QSignalSpy restarted(&planner, &RoutePlanner::guidanceRouteChanged);
    QSignalSpy succeeded(&planner, &RoutePlanner::routeCalculationSucceeded);
    QList<RoutePlanner::State> states;
    connect(&planner, &RoutePlanner::stateChanged, this, [&] {
        states << planner.state();
        if (planner.state() != RoutePlanner::Calculating)
            return;
        QCOMPARE(planner.guiding(), !paused);
        QCOMPARE(planner.guidancePaused(), paused);
        QVERIFY(planner.m_calculationLifecycle.resumingGuidance());
        planner.stopGuidance();
    });
    QVERIFY(planner.quickActionPoint({4, 3}, 1));
    QCOMPARE(states, (QList<RoutePlanner::State>{RoutePlanner::Calculating, RoutePlanner::Idle}));
    QCOMPARE(planner.state(), RoutePlanner::Idle);
    QCOMPARE(planner.m_calculationLifecycle.scheduler.generation(), generation);
    QVERIFY(!planner.m_calculationLifecycle.scheduler.busy());
    QVERIFY(!planner.m_calculationLifecycle.resumingGuidance());
    QVERIFY(!planner.guiding());
    QVERIFY(!planner.guidancePaused());
    QVERIFY(!settings.contains(key));
    QCOMPARE(restarted.count(), 0);
    QCOMPARE(succeeded.count(), 0);
}

void TrackTargetTest::deletionDuringQueuedReplan()
{
    QPointer<RoutePlanner> planner = new RoutePlanner(this);
    planner->setProfile(RouteProvider::aircraftProfile);
    planner->beginTo({2, 1}, QGeoPositionInfo(QGeoCoordinate(0, 0), QDateTime::currentDateTimeUtc()));
    // Keep completion queued while the new requests coalesce.
    planner->m_calculationLifecycle.scheduler.waitForFinished();
    planner->setProfile("car");
    planner->setProfile(RouteProvider::aircraftProfile);
    QVERIFY(planner->m_calculationLifecycle.scheduler.busy());
    QCOMPARE(planner->m_calculationLifecycle.scheduler.generation(), 1);
    QSignalSpy successes(planner, &RoutePlanner::routeCalculationSucceeded);
    QSignalSpy routes(planner, &RoutePlanner::routeChanged);
    connect(planner, &RoutePlanner::resumePendingChanged, this, [&] {
        QVERIFY(!planner->m_calculationLifecycle.scheduler.busy());
        QCOMPARE(planner->m_calculationLifecycle.scheduler.generation(), 1);
        QCOMPARE(planner->state(), RoutePlanner::Calculating);
        delete planner.data();
    });
    QTRY_VERIFY(!planner);
    QCOMPARE(successes.count(), 0);
    QCOMPARE(routes.count(), 0);
}

void TrackTargetTest::settingsInstallSurvivesStop()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath("settings.ini"), QSettings::IniFormat);
    const auto key = QStringLiteral("navigation/activeRoute");
    settings.setValue(key, QVariantMap{{"profile", "invalid"}});
    settings.setValue("routing/gpxPassWholeRoute", true);
    RoutePlanner planner;
    connect(&planner, &RoutePlanner::resumePendingChanged, this, [&] {
        if (planner.resumePending())
            planner.stopGuidance();
    });
    planner.setSettings(settings);
    QVERIFY(!planner.resumePending());
    QVERIFY(!settings.contains(key));
    QVERIFY(planner.trackFromBeginning());
}
