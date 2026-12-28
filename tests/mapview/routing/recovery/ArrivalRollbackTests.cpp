#include <OsmAndCore/QtExtensions.h>

#include "MapViewTest.h"
#include "mapview/routing/progress/StopProgressTestAccess.h"
#include "mapview/routing/TrackTargetTest.h"
#include "routing/RoutePlanner.h"
#include "routing/RouteProvider.h"
#include "tracks/Tracks.h"

#include <QDateTime>
#include <QFile>
#include <QPointer>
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
