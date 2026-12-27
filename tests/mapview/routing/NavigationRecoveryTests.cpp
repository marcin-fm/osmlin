#include "MapViewTest.h"
#include "mapview/routing/progress/StopProgressTestAccess.h"
#include "mapview/routing/TrackTargetTest.h"
#include "routing/RoutePlanner.h"
#include "routing/RouteProvider.h"
#include "tracks/Tracks.h"

#include <QDateTime>
#include <QFile>
#include <QGeoPositionInfo>
#include <QSignalSpy>
#include <QSettings>
#include <QTemporaryDir>
#include <QUrl>
#include <QtTest>

static bool reachArrival(RoutePlanner &planner)
{
    const QGeoPositionInfo fix(QGeoCoordinate(0, 0), QDateTime::currentDateTimeUtc());
    planner.setProfile(RouteProvider::aircraftProfile);
    planner.beginTo({0.02, 0.01}, fix);
    QTest::qWaitFor([&] { return planner.state() == RoutePlanner::Ready; }, 10000);
    if (planner.state() != RoutePlanner::Ready)
        return false;
    planner.startGuidance();
    planner.updatePosition(QGeoPositionInfo(QGeoCoordinate(0.01, 0.01995), QDateTime::currentDateTimeUtc()));
    return planner.arrivalPending();
}

void TrackTargetTest::arrivalRollbackClearSupersedesPublication()
{
    RoutePlanner planner;
    QVERIFY(reachArrival(planner));
    planner.m_profileTransaction.m_router = QStringLiteral("car");
    bool cleared = false;
    connect(&planner, &RoutePlanner::stateChanged, &planner, [&] {
        if (!cleared && planner.state() == RoutePlanner::Ready) {
            cleared = true;
            planner.clear();
        }
    });
    planner.recalculateAfterArrival();
    QTRY_VERIFY(cleared);
    QCOMPARE(planner.state(), RoutePlanner::Idle);
    QVERIFY(!planner.arrivalPending());
    QVERIFY(planner.arrivalError().isEmpty());
}

void TrackTargetTest::arrivalRollbackReplacementSupersedesPublication()
{
    RoutePlanner planner;
    QVERIFY(reachArrival(planner));
    planner.m_profileTransaction.m_router = QStringLiteral("car");
    bool replaced = false;
    connect(&planner, &RoutePlanner::routeChanged, &planner, [&] {
        if (!replaced && planner.state() == RoutePlanner::Ready && !planner.arrivalError().isEmpty()) {
            replaced = true;
            planner.setProfile(RouteProvider::aircraftProfile);
            QVERIFY(planner.quickActionPoint({0.03, 0.01}, 1));
        }
    });
    planner.recalculateAfterArrival();
    QTRY_VERIFY(replaced);
    QTRY_COMPARE(planner.state(), RoutePlanner::Ready);
    QVERIFY(!planner.arrivalPending());
    QCOMPARE(planner.nextTarget(), QGeoCoordinate(0.01, 0.03));
}

void TrackTargetTest::arrivalRollbackDeletionStopsPublication()
{
    QPointer<RoutePlanner> planner = new RoutePlanner;
    QVERIFY(reachArrival(*planner));
    planner->m_profileTransaction.m_router = QStringLiteral("car");
    connect(planner, &RoutePlanner::stateChanged, this, [&] {
        if (planner && planner->state() == RoutePlanner::Ready)
            delete planner.data();
    });
    planner->recalculateAfterArrival();
    QTRY_VERIFY(planner.isNull());
}

void TrackTargetTest::arrivalRollbackPublishesInOrder()
{
    RoutePlanner planner;
    QVERIFY(reachArrival(planner));
    planner.m_profileTransaction.m_router = QStringLiteral("car");
    QStringList events;
    connect(&planner, &RoutePlanner::stateChanged, &planner, [&] {
        if (planner.state() == RoutePlanner::Ready)
            events.append(QStringLiteral("ready"));
    });
    connect(&planner, &RoutePlanner::routeChanged, &planner, [&] {
        if (planner.state() == RoutePlanner::Ready)
            events.append(QStringLiteral("route"));
    });
    connect(&planner, &RoutePlanner::arrivalPendingChanged, &planner, [&] {
        if (planner.arrivalPending())
            events.append(QStringLiteral("arrival"));
    });
    planner.recalculateAfterArrival();
    QTRY_VERIFY(planner.arrivalPending());
    QCOMPARE(events, QStringList({QStringLiteral("ready"), QStringLiteral("route"), QStringLiteral("arrival")}));
    QVERIFY(!planner.arrivalError().isEmpty());
}

void TrackTargetTest::arrivalRollbackDismissalSupersedesPublication()
{
    RoutePlanner planner;
    QVERIFY(reachArrival(planner));
    planner.m_profileTransaction.m_router = QStringLiteral("car");
    bool dismissed = false;
    connect(&planner, &RoutePlanner::stateChanged, &planner, [&] {
        if (!dismissed && planner.state() == RoutePlanner::Ready && !planner.arrivalError().isEmpty()) {
            dismissed = true;
            planner.continueAfterArrival();
        }
    });
    planner.recalculateAfterArrival();
    QTRY_VERIFY(dismissed);
    QCOMPARE(planner.state(), RoutePlanner::Ready);
    QVERIFY(!planner.arrivalPending());
    QVERIFY(planner.arrivalError().isEmpty());
}

void TrackTargetTest::arrivalRollbackDeletionDuringRouteNotification()
{
    QPointer<RoutePlanner> planner = new RoutePlanner;
    QVERIFY(reachArrival(*planner));
    planner->m_profileTransaction.m_router = QStringLiteral("car");
    connect(planner, &RoutePlanner::routeChanged, this, [&] {
        if (planner && planner->state() == RoutePlanner::Ready && !planner->arrivalError().isEmpty())
            delete planner.data();
    });
    planner->recalculateAfterArrival();
    QTRY_VERIFY(planner.isNull());
}

void TrackTargetTest::arrivalRollbackPublishesRestoredStopsInOrder()
{
    RoutePlanner planner;
    QVERIFY(reachArrival(planner));
    planner.m_profileTransaction.m_router = QStringLiteral("car");
    planner.m_planning.targets.m_stops = {QPointF(0.005, 0.005)};
    StopProgressTestAccess::setPassed(planner.m_progressSession, 1);
    QStringList events;
    connect(&planner, &RoutePlanner::stateChanged, &planner, [&] {
        if (planner.state() == RoutePlanner::Ready)
            events.append(QStringLiteral("ready"));
    });
    connect(&planner, &RoutePlanner::routeChanged, &planner, [&] {
        if (planner.state() == RoutePlanner::Ready)
            events.append(QStringLiteral("route"));
    });
    connect(&planner, &RoutePlanner::stopsChanged, &planner, [&] {
        if (planner.state() == RoutePlanner::Ready)
            events.append(QStringLiteral("stops"));
    });
    connect(&planner, &RoutePlanner::arrivalPendingChanged, &planner, [&] {
        if (planner.arrivalPending())
            events.append(QStringLiteral("arrival"));
    });
    planner.recalculateAfterArrival();
    QTRY_VERIFY(planner.arrivalPending());
    QCOMPARE(events, QStringList({QStringLiteral("stops"), QStringLiteral("ready"), QStringLiteral("route"),
                                  QStringLiteral("stops"), QStringLiteral("arrival")}));
}

void TrackTargetTest::arrivalRollbackDeletionDuringStopsNotification()
{
    QPointer<RoutePlanner> planner = new RoutePlanner;
    QVERIFY(reachArrival(*planner));
    planner->m_profileTransaction.m_router = QStringLiteral("car");
    planner->m_planning.targets.m_stops = {QPointF(0.005, 0.005)};
    StopProgressTestAccess::setPassed(planner->m_progressSession, 1);
    connect(planner, &RoutePlanner::stopsChanged, this, [&] {
        if (planner && planner->state() == RoutePlanner::Ready && !planner->arrivalError().isEmpty())
            delete planner.data();
    });
    planner->recalculateAfterArrival();
    QTRY_VERIFY(planner.isNull());
}

void TrackTargetTest::arrivalRollbackStartingGuidanceSupersedesPublication()
{
    RoutePlanner planner;
    QVERIFY(reachArrival(planner));
    planner.m_profileTransaction.m_router = QStringLiteral("car");
    bool started = false;
    connect(&planner, &RoutePlanner::stateChanged, &planner, [&] {
        if (!started && planner.state() == RoutePlanner::Ready && !planner.arrivalError().isEmpty()) {
            started = true;
            planner.startGuidance();
        }
    });
    planner.recalculateAfterArrival();
    QTRY_VERIFY(started);
    QVERIFY(planner.guiding());
    QVERIFY(!planner.arrivalPending());
}

void TrackTargetTest::arrivalRollbackResumingGuidanceSupersedesPublication()
{
    RoutePlanner planner;
    QVERIFY(reachArrival(planner));
    planner.continueAfterArrival();
    planner.startGuidance();
    planner.pauseGuidance();
    QVERIFY(planner.guidancePaused());
    planner.updatePosition(QGeoPositionInfo(QGeoCoordinate(0, 0), QDateTime::currentDateTimeUtc()));
    QVERIFY(planner.quickActionRemoveNext());
    QVERIFY(planner.arrivalPending());
    planner.m_profileTransaction.m_router = QStringLiteral("car");
    bool resumed = false;
    connect(&planner, &RoutePlanner::stateChanged, &planner, [&] {
        if (!resumed && planner.state() == RoutePlanner::Ready && !planner.arrivalError().isEmpty()) {
            resumed = true;
            planner.startGuidance();
        }
    });
    planner.recalculateAfterArrival();
    QTRY_VERIFY(resumed);
    QVERIFY(planner.guiding());
    QVERIFY(!planner.guidancePaused());
    QVERIFY(!planner.arrivalPending());
}

void TrackTargetTest::arrivalRecalculationResumesSuccessfulRoute()
{
    RoutePlanner planner;
    QVERIFY(reachArrival(planner));
    QSignalSpy success(&planner, &RoutePlanner::routeCalculationSucceeded);
    planner.recalculateAfterArrival();
    QTRY_VERIFY(planner.guiding());
    QCOMPARE(success.size(), 1);
    QCOMPARE(planner.state(), RoutePlanner::Ready);
    QVERIFY(!planner.arrivalPending());
    QVERIFY(planner.arrivalError().isEmpty());
}

void TrackTargetTest::arrivalRecalculationUsesLiveDepartureAfterPendingNotification()
{
    RoutePlanner planner;
    QVERIFY(reachArrival(planner));
    const QPointF oldStart = planner.m_planning.targets.start();
    const QList<QPointF> oldStops = {QPointF(0.005, 0.005), QPointF(0.006, 0.006)};
    planner.m_planning.targets.m_stops = oldStops;
    planner.m_profileTransaction.m_router = QStringLiteral("car");
    bool departureObserved = false;
    bool restoredObserved = false;
    connect(&planner, &RoutePlanner::arrivalPendingChanged, &planner, [&] {
        if (!planner.arrivalPending()) {
            planner.m_progressSession.acceptFix(QGeoPositionInfo(
                QGeoCoordinate(0.02, 0.03), QDateTime::currentDateTimeUtc()));
            StopProgressTestAccess::setPassed(planner.m_progressSession, 1);
        }
    });
    connect(&planner, &RoutePlanner::stopsChanged, &planner, [&] {
        if (planner.arrivalError().isEmpty()) {
            departureObserved = planner.m_planning.targets.start() == QPointF(0.03, 0.02)
                && planner.m_planning.targets.allStops() == QList<QPointF>{oldStops.at(1)}
                && !planner.m_calculationLifecycle.guidance.resuming();
        }
    });
    connect(&planner, &RoutePlanner::stateChanged, &planner, [&] {
        if (planner.state() == RoutePlanner::Ready && !planner.arrivalError().isEmpty())
            restoredObserved = planner.m_planning.targets.start() == oldStart
                && planner.m_planning.targets.allStops() == oldStops
                && !planner.m_calculationLifecycle.guidance.resuming();
    });
    planner.recalculateAfterArrival();
    QTRY_VERIFY(planner.arrivalPending());
    QVERIFY(departureObserved);
    QVERIFY(restoredObserved);
}

void TrackTargetTest::arrivalRecalculationClearDuringPendingNotification()
{
    RoutePlanner planner;
    QVERIFY(reachArrival(planner));
    connect(&planner, &RoutePlanner::arrivalPendingChanged, &planner, [&] {
        if (!planner.arrivalPending())
            planner.clear();
    });
    planner.recalculateAfterArrival();
    QCOMPARE(planner.state(), RoutePlanner::Idle);
    QVERIFY(!planner.m_calculationLifecycle.guidance.resuming());
}

void TrackTargetTest::arrivalRecalculationDeletionDuringPendingNotification()
{
    QPointer<RoutePlanner> planner = new RoutePlanner;
    QVERIFY(reachArrival(*planner));
    connect(planner, &RoutePlanner::arrivalPendingChanged, this, [&] { delete planner.data(); });
    planner->recalculateAfterArrival();
    QVERIFY(planner.isNull());
}

void TrackTargetTest::arrivalRecalculationReplacementDuringPendingNotification()
{
    RoutePlanner planner;
    QVERIFY(reachArrival(planner));
    bool replaced = false;
    connect(&planner, &RoutePlanner::arrivalPendingChanged, &planner, [&] {
        if (!replaced && !planner.arrivalPending()) {
            replaced = true;
            planner.beginTo({0.04, 0.02}, QGeoPositionInfo(QGeoCoordinate(0, 0), QDateTime::currentDateTimeUtc()));
        }
    });
    planner.recalculateAfterArrival();
    QVERIFY(replaced);
    QTRY_COMPARE(planner.state(), RoutePlanner::Ready);
    QCOMPARE(planner.nextTarget(), QGeoCoordinate(0.02, 0.04));
    QVERIFY(!planner.guiding());
}

void TrackTargetTest::arrivalRecalculationClearDuringStopsNotification()
{
    RoutePlanner planner;
    QVERIFY(reachArrival(planner));
    planner.m_planning.targets.m_stops = {QPointF(0.005, 0.005)};
    StopProgressTestAccess::setPassed(planner.m_progressSession, 1);
    connect(&planner, &RoutePlanner::stopsChanged, &planner, [&] { planner.clear(); });
    planner.recalculateAfterArrival();
    QCOMPARE(planner.state(), RoutePlanner::Idle);
    QVERIFY(!planner.m_calculationLifecycle.guidance.resuming());
}

void TrackTargetTest::arrivalRecalculationDeletionDuringStopsNotification()
{
    QPointer<RoutePlanner> planner = new RoutePlanner;
    QVERIFY(reachArrival(*planner));
    planner->m_planning.targets.m_stops = {QPointF(0.005, 0.005)};
    StopProgressTestAccess::setPassed(planner->m_progressSession, 1);
    connect(planner, &RoutePlanner::stopsChanged, this, [&] { delete planner.data(); });
    planner->recalculateAfterArrival();
    QVERIFY(planner.isNull());
}

void TrackTargetTest::arrivalRollbackRetainsQuickActionPurpose()
{
    RoutePlanner planner;
    QVERIFY(reachArrival(planner));
    planner.m_calculationLifecycle.guidance.retarget(true);
    planner.m_profileTransaction.m_router = QStringLiteral("car");
    planner.recalculateAfterArrival();
    QTRY_VERIFY(planner.arrivalPending());
    QVERIFY(!planner.arrivalError().isEmpty());
    QVERIFY(planner.m_calculationLifecycle.guidance.quickAction());
    QVERIFY(!planner.m_calculationLifecycle.guidance.resuming());
    QVERIFY(!planner.m_calculationLifecycle.guidance.paused());
}

void TrackTargetTest::arrivalRollbackRestoresFailedTrackContinuation()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QFile source(directory.filePath(QStringLiteral("track.gpx")));
    QVERIFY(source.open(QIODevice::WriteOnly));
    const QByteArray gpx = R"(<gpx version="1.1" xmlns="http://www.topografix.com/GPX/1/1"><trk><trkseg><trkpt lat="0" lon="0"/><trkpt lat="0" lon="0.02"/></trkseg></trk></gpx>)";
    QCOMPARE(source.write(gpx), gpx.size());
    source.close();
    Tracks tracks(directory.filePath(QStringLiteral("tracks")));
    QVERIFY(tracks.importGpx(QUrl::fromLocalFile(source.fileName())));
    RoutePlanner planner;
    planner.setProfile(RouteProvider::aircraftProfile);
    const QGeoPositionInfo fix(QGeoCoordinate(0, 0), QDateTime::currentDateTimeUtc());
    QVERIFY(planner.followTrack(&tracks, 0, 0, -1, fix));
    QTRY_COMPARE(planner.state(), RoutePlanner::Ready);
    planner.startGuidance();
    planner.updatePosition(QGeoPositionInfo(QGeoCoordinate(0, 0.01995), QDateTime::currentDateTimeUtc()));
    QVERIFY(planner.arrivalPending());
    const auto previousPoints = planner.m_result.m_route.points;
    const auto previousStart = planner.trackFollowingState().approachState().start();
    auto invalidSelection = planner.trackSelection();
    invalidSelection.segment = 99;
    planner.trackFollowingState().setSelection(invalidSelection);
    planner.recalculateAfterArrival();
    QTRY_VERIFY(planner.arrivalPending());
    QVERIFY(!planner.arrivalError().isEmpty());
    QCOMPARE(planner.state(), RoutePlanner::Ready);
    QCOMPARE(planner.m_result.m_route.points, previousPoints);
    QCOMPARE(planner.trackFollowingState().approachState().start(), previousStart);
}

void MapViewTest::serializesSavedNavigation()
{
    using namespace NavigationRecovery;
    SavedNavigation state;
    state.profile = QStringLiteral("aircraft");
    QVERIFY(!serialize(state));
    state.destination = QPointF(3, 4);
    state.stops = {QPointF(1, 2)};
    const QVariantMap ordinary{{QStringLiteral("profile"), QStringLiteral("aircraft")},
        {QStringLiteral("paused"), false}, {QStringLiteral("destination"), QPointF(3, 4)},
        {QStringLiteral("stops"), QVariantList{QPointF(1, 2)}}};
    QCOMPARE(*serialize(state), ordinary);
    state.followingTrack = true;
    QVERIFY(!serialize(state));
    state.trackFile = QStringLiteral("route.gpx");
    state.segment = 2;
    state.route = -1;
    state.reverse = true;
    state.fromBeginning = true;
    state.routeConnections = false;
    state.connectRoutePointsStraight = true;
    state.remaining = 12.5;
    state.paused = true;
    auto expected = ordinary;
    expected[QStringLiteral("paused")] = true;
    expected.insert(QStringLiteral("track"), QStringLiteral("route.gpx"));
    expected.insert(QStringLiteral("segment"), 2);
    expected.insert(QStringLiteral("route"), -1);
    expected.insert(QStringLiteral("reverse"), true);
    expected.insert(QStringLiteral("fromBeginning"), true);
    expected.insert(QStringLiteral("routeConnections"), false);
    expected.insert(QStringLiteral("connectRoutePointsStraight"), true);
    expected.insert(QStringLiteral("remaining"), 12.5);
    expected.insert(QStringLiteral("trackTargets"), true);
    QCOMPARE(*serialize(state), expected);
    state.destination.reset();
    state.trackDestination = QPointF(9, 8);
    state.remaining.reset();
    expected.remove(QStringLiteral("trackTargets"));
    expected.remove(QStringLiteral("stops"));
    expected.remove(QStringLiteral("remaining"));
    expected[QStringLiteral("destination")] = QPointF(9, 8);
    QCOMPARE(*serialize(state), expected);
    state.trackDestination.reset();
    expected.remove(QStringLiteral("destination"));
    QCOMPARE(*serialize(state), expected);

    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("navigation.ini")), QSettings::IniFormat);
    RoutePlanner planner;
    planner.setSettings(settings);
    planner.m_profileTransaction.m_router = QStringLiteral("aircraft");
    planner.m_planning.targets.m_end = QPointF(3, 4);
    planner.m_planning.targets.m_destinationSet = true;
    planner.m_planning.targets.m_stops = {QPointF(0, 0), QPointF(1, 2)};
    StopProgressTestAccess::setPassed(planner.m_progressSession, 1);
    settings.setValue(activeRouteKey, QStringLiteral("unchanged"));
    planner.saveNavigation();
    QCOMPARE(settings.value(activeRouteKey).toString(), QStringLiteral("unchanged"));
    planner.m_calculationLifecycle.finishInitialization(false);
    planner.saveNavigation();
    QCOMPARE(settings.value(activeRouteKey).toMap(), ordinary);
    QSettings reopened(directory.filePath(QStringLiteral("navigation.ini")), QSettings::IniFormat);
    QCOMPARE(reopened.value(activeRouteKey).toMap(), ordinary);
    planner.m_calculationLifecycle.resetPresentation(true);
    planner.m_calculationLifecycle.finishInitialization(true);
    planner.saveNavigation();
    QCOMPARE(settings.value(activeRouteKey).toMap().value(QStringLiteral("paused")), QVariant(true));
    planner.m_planning.targets.m_destinationSet = false;
    planner.saveNavigation();
    QVERIFY(!settings.contains(activeRouteKey));
}

void MapViewTest::resumesActiveNavigation()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("resume.ini")), QSettings::IniFormat);
    const QGeoPositionInfo fix(QGeoCoordinate(0, 0), QDateTime::currentDateTimeUtc());
    {
        RoutePlanner planner;
        planner.setSettings(settings);
        planner.setProfile(RouteProvider::aircraftProfile);
        planner.beginTo({0.02, 0.01}, fix);
        QTRY_COMPARE(planner.state(), RoutePlanner::Ready);
        planner.startGuidance();
        QVERIFY(settings.contains(QStringLiteral("navigation/activeRoute")));
    }
    RoutePlanner restored;
    restored.setSettings(settings);
    restored.restoreNavigation(nullptr, {});
    QVERIFY(!restored.guiding());
    QVERIFY(restored.resumePending());
    QVERIFY(!restored.resumeProblem().isEmpty());
    restored.restoreNavigation(nullptr, fix);
    QTRY_VERIFY(restored.guiding());
    QCOMPARE(restored.profile(), RouteProvider::aircraftProfile);
    QCOMPARE(restored.nextTarget(), QGeoCoordinate(0.01, 0.02));
    restored.stopGuidance();
    QVERIFY(!settings.contains(QStringLiteral("navigation/activeRoute")));
    RoutePlanner stopped;
    stopped.setSettings(settings);
    stopped.restoreNavigation(nullptr, fix);
    QVERIFY(!stopped.guiding());

    // A normal route keeps its destination available for the arrival actions.
    restored.startGuidance();
    const QGeoPositionInfo arrival(QGeoCoordinate(0.01, 0.01995), QDateTime::currentDateTimeUtc());
    restored.updatePosition(arrival);
    QVERIFY(!restored.guiding());
    QVERIFY(restored.arrivalPending());
    restored.continueAfterArrival();
    QVERIFY(!restored.arrivalPending());
    QCOMPARE(restored.state(), RoutePlanner::Ready);
    restored.recalculateAfterArrival(); // No pending confirmation: no action.
    QCOMPARE(restored.state(), RoutePlanner::Ready);
    restored.startGuidance();
    restored.updatePosition(arrival);
    QVERIFY(restored.arrivalPending());
    // A failed continuation must leave the arrived route and its actions available.
    restored.m_profileTransaction.m_router = QStringLiteral("car");
    restored.m_maps.clear();
    const auto arrivedStart = restored.m_planning.targets.m_start;
    restored.recalculateAfterArrival();
    QTRY_VERIFY(restored.arrivalPending());
    QCOMPARE(restored.state(), RoutePlanner::Ready);
    QVERIFY(!restored.arrivalError().isEmpty());
    QCOMPARE(restored.m_planning.targets.m_start, arrivedStart);
    QCOMPARE(restored.nextTarget(), QGeoCoordinate(0.01, 0.02));
    restored.m_profileTransaction.m_router = RouteProvider::aircraftProfile;
    restored.finishArrival();
    QCOMPARE(restored.state(), RoutePlanner::Idle);
    QVERIFY(!restored.arrivalPending());
    QVERIFY(restored.arrivalError().isEmpty());

    // Recalculation always resumes, including after a prior paused restore.
    restored.beginTo({0.02, 0.01}, fix);
    QTRY_COMPARE(restored.state(), RoutePlanner::Ready);
    restored.startGuidance();
    restored.updatePosition(arrival);
    QVERIFY(restored.arrivalPending());
    restored.m_calculationLifecycle.guidance.restore(true);
    restored.m_calculationLifecycle.guidance.rollbackArrival();
    QVERIFY(restored.m_calculationLifecycle.guidance.paused());
    QVERIFY(!restored.m_calculationLifecycle.guidance.resuming());
    restored.recalculateAfterArrival();
    QTRY_VERIFY(restored.guiding());
    QVERIFY(!restored.guidancePaused());
    restored.updatePosition(arrival);
    QVERIFY(restored.arrivalPending());
    restored.recalculateAfterArrival();
    restored.clear();
    restored.m_calculationLifecycle.scheduler.m_worker.waitForFinished();
    QCoreApplication::processEvents();
    QCOMPARE(restored.state(), RoutePlanner::Idle);
    QVERIFY(!restored.guiding());
    QVERIFY(!restored.arrivalPending());
    QVERIFY(!settings.contains(QStringLiteral("navigation/activeRoute")));
}

static void recoveryProblemNotificationAllowsSynchronousDiscard()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("resume.ini")), QSettings::IniFormat);
    settings.setValue(QStringLiteral("navigation/activeRoute"),
                      QVariantMap{{QStringLiteral("profile"), QStringLiteral("invalid")}});
    RoutePlanner planner;
    planner.setSettings(settings);
    QList<QString> observations;
    QObject::connect(&planner, &RoutePlanner::resumePendingChanged, &planner, [&] {
        observations.append(QStringLiteral("%1:%2:%3")
            .arg(planner.resumePending()).arg(planner.resumeProblem().isEmpty())
            .arg(settings.contains(QStringLiteral("navigation/activeRoute"))));
        if (planner.resumePending() && !planner.resumeProblem().isEmpty())
            planner.discardSavedNavigation();
    });

    planner.restoreNavigation(nullptr, QGeoPositionInfo(QGeoCoordinate(0, 0), QDateTime::currentDateTimeUtc()));

    QCOMPARE(observations, (QList<QString>{QStringLiteral("1:0:1"), QStringLiteral("0:1:1")}));
    QVERIFY(!planner.resumePending());
    QVERIFY(!settings.contains(QStringLiteral("navigation/activeRoute")));
}

static void recoveryNotificationAllowsSynchronousDeletion(bool valid)
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("resume.ini")), QSettings::IniFormat);
    settings.setValue(QStringLiteral("navigation/activeRoute"),
                      QVariantMap{{QStringLiteral("profile"), valid ? RouteProvider::aircraftProfile
                                                                     : QStringLiteral("invalid")},
                                  {QStringLiteral("destination"), QPointF(0.02, 0.01)}});
    QPointer<RoutePlanner> planner = new RoutePlanner;
    planner->setSettings(settings);
    bool notified = false;
    QObject::connect(planner, &RoutePlanner::resumePendingChanged, [&] {
        notified = true;
        delete planner.data();
    });
    planner->restoreNavigation(nullptr, QGeoPositionInfo(QGeoCoordinate(0, 0), QDateTime::currentDateTimeUtc()));
    QVERIFY(notified);
    QVERIFY(planner.isNull());
}

static void recoveryAcceptedNotificationDiscardDoesNotCancelAcceptedResume()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("resume.ini")), QSettings::IniFormat);
    settings.setValue(QStringLiteral("navigation/activeRoute"),
                      QVariantMap{{QStringLiteral("profile"), RouteProvider::aircraftProfile},
                                  {QStringLiteral("destination"), QPointF(0.02, 0.01)}});
    RoutePlanner planner;
    planner.setSettings(settings);
    bool discarded = false;
    QObject::connect(&planner, &RoutePlanner::resumePendingChanged, &planner, [&] {
        if (!planner.resumePending() && !discarded) {
            discarded = true;
            planner.discardSavedNavigation();
        }
    });
    planner.restoreNavigation(nullptr, QGeoPositionInfo(QGeoCoordinate(0, 0), QDateTime::currentDateTimeUtc()));
    QVERIFY(discarded);
    QTRY_VERIFY(planner.guiding());
    QVERIFY(settings.contains(QStringLiteral("navigation/activeRoute")));
}

static void recoveryRetryWaitsForExplicitRequestAfterBlockedFailure()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("resume.ini")), QSettings::IniFormat);
    settings.setValue(QStringLiteral("navigation/activeRoute"),
                      QVariantMap{{QStringLiteral("profile"), QStringLiteral("invalid")},
                                  {QStringLiteral("destination"), QPointF(0.02, 0.01)}});
    RoutePlanner planner;
    planner.setSettings(settings);
    const QGeoPositionInfo fix(QGeoCoordinate(0, 0), QDateTime::currentDateTimeUtc());
    planner.restoreNavigation(nullptr, fix);
    QVERIFY(planner.resumePending());
    QVERIFY(!planner.resumeProblem().isEmpty());

    settings.setValue(QStringLiteral("navigation/activeRoute"),
                      QVariantMap{{QStringLiteral("profile"), RouteProvider::aircraftProfile},
                                  {QStringLiteral("destination"), QPointF(0.02, 0.01)}});
    planner.restoreNavigation(nullptr, fix);
    QVERIFY(planner.resumePending());
    QVERIFY(planner.resumeProblem().isEmpty());
    QVERIFY(!planner.guiding());
    planner.resumeSavedNavigation();
    QVERIFY(!planner.resumePending());
    QTRY_VERIFY(planner.guiding());
}

static void recoveryRetryUsesReentrantUpdatedFix()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("resume.ini")), QSettings::IniFormat);
    settings.setValue(QStringLiteral("navigation/activeRoute"),
                      QVariantMap{{QStringLiteral("profile"), QStringLiteral("invalid")},
                                  {QStringLiteral("destination"), QPointF(0.02, 0.01)}});
    RoutePlanner planner;
    planner.setSettings(settings);
    const auto now = QDateTime::currentDateTimeUtc();
    const QGeoPositionInfo first(QGeoCoordinate(0, 0), now);
    const QGeoPositionInfo updated(QGeoCoordinate(0.003, 0.004), now);
    planner.restoreNavigation(nullptr, first);
    QVERIFY(!planner.resumeProblem().isEmpty());
    settings.setValue(QStringLiteral("navigation/activeRoute"),
                      QVariantMap{{QStringLiteral("profile"), RouteProvider::aircraftProfile},
                                  {QStringLiteral("destination"), QPointF(0.02, 0.01)}});
    bool reentered = false;
    QObject::connect(&planner, &RoutePlanner::resumePendingChanged, &planner, [&] {
        if (!reentered && planner.resumePending() && planner.resumeProblem().isEmpty()) {
            reentered = true;
            planner.restoreNavigation(nullptr, updated);
        }
    });
    planner.resumeSavedNavigation();
    QVERIFY(reentered);
    QTRY_VERIFY(planner.guiding());
    QCOMPARE(planner.routeStart(), updated.coordinate());
}

void MapViewTest::rejectsInvalidNavigationResume()
{
    recoveryProblemNotificationAllowsSynchronousDiscard();
    recoveryNotificationAllowsSynchronousDeletion(false);
    recoveryNotificationAllowsSynchronousDeletion(true);
    recoveryAcceptedNotificationDiscardDoesNotCancelAcceptedResume();
    recoveryRetryWaitsForExplicitRequestAfterBlockedFailure();
    recoveryRetryUsesReentrantUpdatedFix();
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("resume.ini")), QSettings::IniFormat);
    const QGeoPositionInfo fix(QGeoCoordinate(0, 0), QDateTime::currentDateTimeUtc());
    settings.setValue(QStringLiteral("navigation/activeRoute"),
                      QVariantMap{{QStringLiteral("profile"), QStringLiteral("invalid")},
                                  {QStringLiteral("destination"), QPointF(0, 0)}});
    RoutePlanner invalid;
    invalid.setSettings(settings);
    invalid.restoreNavigation(nullptr, fix);
    QVERIFY(invalid.resumePending());
    QVERIFY(!invalid.resumeProblem().isEmpty());
    invalid.discardSavedNavigation();
    QVERIFY(!settings.contains(QStringLiteral("navigation/activeRoute")));
    settings.setValue(QStringLiteral("navigation/activeRoute"),
                      QVariantMap{{QStringLiteral("profile"), RouteProvider::aircraftProfile},
                                  {QStringLiteral("track"), QStringLiteral("missing.gpx")},
                                  {QStringLiteral("segment"), -1}, {QStringLiteral("route"), -1}});
    RoutePlanner missing;
    missing.setSettings(settings);
    missing.restoreNavigation(nullptr, fix);
    QVERIFY(!missing.guiding());
    QVERIFY(missing.resumePending());
    QVERIFY(!missing.resumeProblem().isEmpty());
    missing.resumeSavedNavigation();
    QVERIFY(settings.contains(QStringLiteral("navigation/activeRoute")));
    missing.discardSavedNavigation();
    QVERIFY(!settings.contains(QStringLiteral("navigation/activeRoute")));

    settings.setValue(QStringLiteral("navigation/activeRoute"),
                      QVariantMap{{QStringLiteral("profile"), QStringLiteral("car")},
                                  {QStringLiteral("destination"), QPointF(0.02, 0.01)}});
    RoutePlanner noMaps;
    noMaps.setSettings(settings);
    noMaps.restoreNavigation(nullptr, fix);
    QVERIFY(noMaps.resumePending());
    QVERIFY(!noMaps.resumeProblem().isEmpty());
    noMaps.resumeSavedNavigation();
    QVERIFY(!noMaps.guiding());
    QVERIFY(settings.contains(QStringLiteral("navigation/activeRoute")));
    noMaps.setMaps({QUrl::fromLocalFile(QStringLiteral(OSMLIN_TEST_MAP))});
    noMaps.restoreNavigation(nullptr, fix);
    QVERIFY(noMaps.resumePending());
    noMaps.setMaps({});
    QVERIFY(settings.contains(QStringLiteral("navigation/activeRoute")));
    noMaps.discardSavedNavigation();
}

void MapViewTest::resumesNavigationFromGpx()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("resume.ini")), QSettings::IniFormat);
    const QGeoPositionInfo fix(QGeoCoordinate(0, 0), QDateTime::currentDateTimeUtc());
    QFile source(directory.filePath(QStringLiteral("track.gpx")));
    QVERIFY(source.open(QIODevice::WriteOnly));
    const QByteArray gpx = R"(<gpx version="1.1" xmlns="http://www.topografix.com/GPX/1/1">
        <trk><trkseg><trkpt lat="0" lon="0"/><trkpt lat="0" lon="0.02"/></trkseg></trk></gpx>)";
    QCOMPARE(source.write(gpx), gpx.size());
    source.close();
    Tracks tracks(directory.filePath(QStringLiteral("tracks")));
    QVERIFY(tracks.importGpx(QUrl::fromLocalFile(source.fileName())));
    // Legacy persisted segment indexes count empty segments as well. Restoring
    // one must not silently navigate a different non-empty segment.
    {
        QFile segmentedSource(directory.filePath(QStringLiteral("segmented.gpx")));
        QVERIFY(segmentedSource.open(QIODevice::WriteOnly));
        const QByteArray segmented = R"(<gpx version="1.1" xmlns="http://www.topografix.com/GPX/1/1"><trk>
            <trkseg/>
            <trkseg><trkpt lat="0" lon="0"/><trkpt lat="0" lon="0.02"/></trkseg>
            <trkseg><trkpt lat="1" lon="1"/><trkpt lat="1" lon="1.02"/></trkseg>
            </trk></gpx>)";
        QCOMPARE(segmentedSource.write(segmented), segmented.size());
        segmentedSource.close();
        Tracks segmentedTracks(directory.filePath(QStringLiteral("segmented-tracks")));
        QVERIFY(segmentedTracks.importGpx(QUrl::fromLocalFile(segmentedSource.fileName())));
        const QVariantMap saved{{QStringLiteral("profile"), RouteProvider::aircraftProfile},
                                {QStringLiteral("track"), segmentedTracks.fileName(0)},
                                {QStringLiteral("segment"), 1}, {QStringLiteral("route"), -1},
                                {QStringLiteral("destination"), QPointF(0.02, 0)},
                                {QStringLiteral("paused"), true}};
        settings.setValue(QStringLiteral("navigation/activeRoute"), saved);
        {
            RoutePlanner restored;
            restored.setSettings(settings);
            restored.restoreNavigation(&segmentedTracks, fix);
            QTRY_VERIFY(restored.guidancePaused());
            QVERIFY(restored.followingTrack());
            QCOMPARE(restored.trackSelection().segment, 1);
            QCOMPARE(restored.m_result.m_route.points.constLast(), QPointF(0.02, 0));
        }
        auto invalid = saved;
        invalid.insert(QStringLiteral("segment"), 99);
        settings.setValue(QStringLiteral("navigation/activeRoute"), invalid);
        {
            RoutePlanner fallback;
            fallback.setSettings(settings);
            fallback.restoreNavigation(&segmentedTracks, fix);
            QTRY_VERIFY(fallback.guidancePaused());
            QVERIFY(!fallback.followingTrack());
            QCOMPARE(fallback.m_result.m_route.points.constLast(), QPointF(0.02, 0));
        }
        settings.remove(QStringLiteral("navigation/activeRoute"));
    }
    {
        RoutePlanner planner;
        planner.setSettings(settings);
        planner.setProfile(RouteProvider::aircraftProfile);
        QVERIFY(planner.followTrack(&tracks, 0, 0, -1, fix));
        QTRY_COMPARE(planner.state(), RoutePlanner::Ready);
        planner.startGuidance();
        const QGeoPositionInfo first(QGeoCoordinate(0, 0.002), QDateTime::currentDateTimeUtc());
        const QGeoPositionInfo second(QGeoCoordinate(0, 0.010), QDateTime::currentDateTimeUtc());
        const QGeoPositionInfo estimated(QGeoCoordinate(0, 0.015), QDateTime::currentDateTimeUtc());
        planner.updatePosition(first);
        const double before = settings.value(QStringLiteral("navigation/activeRoute")).toMap()
                                  .value(QStringLiteral("remaining")).toDouble();
        planner.updatePosition(second);
        const double after = settings.value(QStringLiteral("navigation/activeRoute")).toMap()
                                 .value(QStringLiteral("remaining")).toDouble();
        QVERIFY(after < before - 500);
        planner.updatePosition(estimated, true);
        QCOMPARE(settings.value(QStringLiteral("navigation/activeRoute")).toMap()
                     .value(QStringLiteral("remaining")).toDouble(), after);
        planner.pauseGuidance();
        QCOMPARE(settings.value(QStringLiteral("navigation/activeRoute")).toMap()
                     .value(QStringLiteral("remaining")).toDouble(), after);
        planner.stopGuidance();
    }
    {
        RoutePlanner planner;
        planner.setSettings(settings);
        planner.setProfile(QStringLiteral("bicycle"));
        QVERIFY(planner.followTrack(&tracks, 0, 0, -1, fix));
        QTRY_COMPARE(planner.state(), RoutePlanner::Ready);
        planner.reverse();
        QTRY_COMPARE(planner.state(), RoutePlanner::Ready);
        planner.setTrackFromBeginning(true);
        QTRY_COMPARE(planner.state(), RoutePlanner::Ready);
        planner.setTrackRouteConnections(false);
        QTRY_COMPARE(planner.state(), RoutePlanner::Ready);
        planner.startGuidance();
        planner.pauseGuidance();
        QVERIFY(planner.guidancePaused());
        const auto savedNavigation = settings.value(QStringLiteral("navigation/activeRoute"));
        planner.setTrackFromBeginning(false);
        planner.setTrackRouteConnections(true);
        planner.setTrackRecalculateReverse(!planner.trackRecalculateReverse());
        planner.setTrackConnectRoutePointsStraight(!planner.trackConnectRoutePointsStraight());
        planner.reverse();
        QVERIFY(planner.guidancePaused());
        QVERIFY(planner.trackFromBeginning());
        QVERIFY(!planner.trackRouteConnections());
        QCOMPARE(settings.value(QStringLiteral("navigation/activeRoute")), savedNavigation);
    }
    {
        RoutePlanner restored;
        restored.setSettings(settings);
        restored.restoreNavigation(&tracks, fix);
        QTRY_VERIFY(restored.guidancePaused());
        QCOMPARE(restored.profile(), QStringLiteral("bicycle"));
        QVERIFY(restored.followingTrack());
        QVERIFY(restored.trackSelection().reverse);
        QCOMPARE(restored.trackSelection().segment, 0);
        QVERIFY(restored.trackFromBeginning());
        QVERIFY(!restored.trackRouteConnections());
        restored.startGuidance();
        QVERIFY(restored.guiding());
        restored.stopGuidance();
        QVERIFY(!settings.contains(QStringLiteral("navigation/activeRoute")));
    }
    // Missing maps do not prevent reopening a track: failed connectors use
    // the same straight-line fallback as the original calculation.
    settings.setValue(QStringLiteral("navigation/activeRoute"),
                      QVariantMap{{QStringLiteral("profile"), QStringLiteral("bicycle")},
                                   {QStringLiteral("track"), tracks.fileName(0)},
                                   {QStringLiteral("segment"), 0}, {QStringLiteral("route"), -1},
                                   {QStringLiteral("routeConnections"), true},
                                   {QStringLiteral("connectRoutePointsStraight"), true},
                                   {QStringLiteral("remaining"), 500.0}});
    {
        RoutePlanner restored;
        restored.setSettings(settings);
        QSignalSpy straightChanged(&restored, &RoutePlanner::trackConnectRoutePointsStraightChanged);
        restored.restoreNavigation(&tracks, fix);
        QTRY_VERIFY(restored.guiding());
        QVERIFY(restored.followingTrack());
        QVERIFY(restored.trackRouteConnections());
        QVERIFY(restored.trackConnectRoutePointsStraight());
        QVERIFY(!straightChanged.isEmpty());
        restored.stopGuidance();
    }
    // An existing file with a no-longer-valid selection fails calculation;
    // retain it rather than silently deleting the saved journey.
    settings.setValue(QStringLiteral("navigation/activeRoute"),
                      QVariantMap{{QStringLiteral("profile"), QStringLiteral("bicycle")},
                                   {QStringLiteral("track"), tracks.fileName(0)},
                                   {QStringLiteral("segment"), 99}, {QStringLiteral("route"), -1},
                                   {QStringLiteral("routeConnections"), false}});
    RoutePlanner failed;
    failed.setSettings(settings);
    failed.restoreNavigation(&tracks, fix);
    QTRY_COMPARE(failed.state(), RoutePlanner::Failed);
    QVERIFY(settings.contains(QStringLiteral("navigation/activeRoute")));
    QVERIFY(failed.resumePending());
    // A changed GPX can make the original selection usable again. Retry must
    // reopen the file rather than retaining the failed document in memory.
    QFile managed(directory.filePath(QStringLiteral("tracks/") + tracks.fileName(0)));
    QVERIFY(managed.open(QIODevice::WriteOnly | QIODevice::Truncate));
    QByteArray repaired = R"(<gpx version="1.1" xmlns="http://www.topografix.com/GPX/1/1"><trk>)";
    for (int i = 0; i < 100; ++i)
        repaired += R"(<trkseg><trkpt lat="0" lon="0"/><trkpt lat="0" lon="0.02"/></trkseg>)";
    repaired += "</trk></gpx>";
    QCOMPARE(managed.write(repaired), repaired.size());
    managed.close();
    failed.resumeSavedNavigation();
    QTRY_VERIFY(failed.guiding());
    QCOMPARE(failed.trackSelection().segment, 99);
    failed.stopGuidance();
    QVERIFY(!settings.contains(QStringLiteral("navigation/activeRoute")));
    const QVariantMap trackWithDestination{{QStringLiteral("profile"), RouteProvider::aircraftProfile},
                                           {QStringLiteral("track"), tracks.fileName(0)},
                                           {QStringLiteral("segment"), 0}, {QStringLiteral("route"), -1},
                                           {QStringLiteral("destination"), QPointF(0.02, 0)},
                                           {QStringLiteral("paused"), true}};
    auto staleSelection = trackWithDestination;
    staleSelection.insert(QStringLiteral("segment"), 100);
    settings.setValue(QStringLiteral("navigation/activeRoute"), staleSelection);
    {
        RoutePlanner fallback;
        fallback.setSettings(settings);
        fallback.restoreNavigation(&tracks, fix);
        QTRY_VERIFY(fallback.guidancePaused());
        QVERIFY(!fallback.followingTrack());
        QCOMPARE(fallback.m_result.m_route.points.constLast(), QPointF(0.02, 0));
    }
    QVERIFY(managed.open(QIODevice::WriteOnly | QIODevice::Truncate));
    QCOMPARE(managed.write("<gpx><broken"), qint64(12));
    managed.close();
    auto withoutDestination = trackWithDestination;
    withoutDestination.remove(QStringLiteral("destination"));
    settings.setValue(QStringLiteral("navigation/activeRoute"), withoutDestination);
    {
        RoutePlanner retry;
        retry.setSettings(settings);
        retry.restoreNavigation(&tracks, fix);
        QVERIFY(retry.resumePending());
        QVERIFY(!retry.resumeProblem().isEmpty());
        QVERIFY(managed.open(QIODevice::WriteOnly | QIODevice::Truncate));
        QCOMPARE(managed.write(gpx), gpx.size());
        managed.close();
        retry.resumeSavedNavigation();
        QTRY_VERIFY(retry.guidancePaused());
        QVERIFY(retry.followingTrack());
    }
    QVERIFY(managed.open(QIODevice::WriteOnly | QIODevice::Truncate));
    QCOMPARE(managed.write("<gpx><broken"), qint64(12));
    managed.close();
    settings.setValue(QStringLiteral("navigation/activeRoute"), trackWithDestination);
    {
        RoutePlanner fallback;
        fallback.setSettings(settings);
        fallback.restoreNavigation(&tracks, fix);
        QTRY_VERIFY(fallback.guidancePaused());
        QVERIFY(!fallback.followingTrack());
        QCOMPARE(fallback.m_result.m_route.points.constLast(), QPointF(0.02, 0));
    }
    QVERIFY(managed.remove());
    {
        Tracks emptyTracks(directory.filePath(QStringLiteral("tracks")));
        QCOMPARE(emptyTracks.rowForFile(tracks.fileName(0)), -1);
        settings.setValue(QStringLiteral("navigation/activeRoute"), withoutDestination);
        RoutePlanner retry;
        retry.setSettings(settings);
        retry.restoreNavigation(&emptyTracks, fix);
        QVERIFY(retry.resumePending());
        QVERIFY(managed.open(QIODevice::WriteOnly));
        QCOMPARE(managed.write(gpx), gpx.size());
        managed.close();
        retry.resumeSavedNavigation();
        QTRY_VERIFY(retry.guidancePaused());
        QVERIFY(retry.followingTrack());
        QVERIFY(managed.remove());
    }
    settings.setValue(QStringLiteral("navigation/activeRoute"), trackWithDestination);
    {
        RoutePlanner fallback;
        fallback.setSettings(settings);
        fallback.restoreNavigation(&tracks, fix);
        QTRY_VERIFY(fallback.guidancePaused());
        QVERIFY(!fallback.followingTrack());
        QCOMPARE(fallback.m_result.m_route.points.constLast(), QPointF(0.02, 0));
    }
    QVERIFY(managed.open(QIODevice::WriteOnly));
    QCOMPARE(managed.write(gpx), gpx.size());
    managed.close();
    QVERIFY(source.open(QIODevice::WriteOnly | QIODevice::Truncate));
    const QByteArray routes = R"(<gpx version="1.1" xmlns="http://www.topografix.com/GPX/1/1">
        <rte><rtept lat="0" lon="0"/><rtept lat="0" lon="0.01"/></rte>
        <rte><rtept lat="0" lon="0"/><rtept lat="0" lon="0.04"/></rte></gpx>)";
    QCOMPARE(source.write(routes), routes.size());
    source.close();
    QVERIFY(tracks.importGpx(QUrl::fromLocalFile(source.fileName())));
    const int row = tracks.rowCount() - 1;
    const QPointF destination(0.04, 0);
    {
        RoutePlanner planner;
        planner.setSettings(settings);
        planner.setProfile(RouteProvider::aircraftProfile);
        QVERIFY(planner.followTrack(&tracks, row, -1, 1, fix));
        QTRY_COMPARE(planner.state(), RoutePlanner::Ready);
        QCOMPARE(planner.m_result.m_route.points.constLast(), destination);
        planner.startGuidance();
        planner.pauseGuidance();
        QVERIFY(planner.guidancePaused());
    }
    {
        RoutePlanner restored;
        restored.setSettings(settings);
        restored.restoreNavigation(&tracks, fix);
        QTRY_VERIFY(restored.guidancePaused());
        QCOMPARE(restored.trackSelection().route, 1);
        QCOMPARE(restored.m_result.m_route.points.constLast(), destination);
    }
    {
        RoutePlanner restored;
        restored.setSettings(settings);
        restored.restoreNavigation(nullptr, fix);
        QTRY_VERIFY(restored.guidancePaused());
        QVERIFY(!restored.followingTrack());
        QCOMPARE(restored.m_result.m_route.points.constLast(), destination);
        const auto saved = settings.value(QStringLiteral("navigation/activeRoute")).toMap();
        QCOMPARE(saved.value(QStringLiteral("destination")).toPointF(), destination);
        QVERIFY(!saved.contains(QStringLiteral("track")));
    }
}
