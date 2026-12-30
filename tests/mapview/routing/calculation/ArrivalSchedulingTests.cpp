#include <OsmAndCore/QtExtensions.h>

#include "MapViewTest.h"
#include "mapview/routing/TrackTargetTest.h"
#include "routing/RoutePlanner.h"

#include <QPromise>
#include <QSettings>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QUrlQuery>
#include <QtTest>

void TrackTargetTest::arrivalTransactionFollowsSchedulerReplacementAndDiscard()
{
    CalculationLifecycle lifecycle;
    auto &scheduler = lifecycle.scheduler;
    ArrivalRecalculation arrival;
    QPromise<RouteProvider::Route> first;
    QPromise<RouteProvider::Route> replacement;
    first.start();
    replacement.start();
    arrival.setPending(true);
    QVERIFY(arrival.begin(true, true, {}));
    int published = 0;
    connect(&scheduler, &RouteCalculationScheduler::replacementRequested, &scheduler, [&] {
        lifecycle.scheduler.schedule(RouteCalculationScheduler::Request::Replan,
            [&] { return replacement.future(); });
    });
    connect(&scheduler, &RouteCalculationScheduler::resultReady, &scheduler,
            [&](const RouteProvider::Route &result) {
        ++published;
        QCOMPARE(arrival.complete(!result.error.isEmpty()).outcome, ArrivalRecalculation::Outcome::Rollback);
    });
    lifecycle.scheduler.schedule(RouteCalculationScheduler::Request::Replan,
        [&] { return first.future(); });
    lifecycle.scheduler.schedule(RouteCalculationScheduler::Request::Replan,
        [&] { return replacement.future(); });
    RouteProvider::Route failed;
    failed.error = QStringLiteral("failed");
    first.addResult(failed);
    first.finish();
    QTRY_COMPARE_WITH_TIMEOUT(scheduler.generation(), quint64(2), 15000);
    QCOMPARE(published, 0);
    replacement.addResult(failed);
    replacement.finish();
    QTRY_COMPARE_WITH_TIMEOUT(published, 1, 15000);
    QCOMPARE(arrival.complete(true).outcome, ArrivalRecalculation::Outcome::Ordinary);

    QPromise<RouteProvider::Route> discarded;
    discarded.start();
    arrival.setPending(true);
    QVERIFY(arrival.begin(true, true, {}));
    lifecycle.scheduler.schedule(RouteCalculationScheduler::Request::Replan,
        [&] { return discarded.future(); });
    arrival.cancel();
    scheduler.cancelPendingAndDiscard();
    discarded.addResult(failed);
    discarded.finish();
    QTRY_VERIFY_WITH_TIMEOUT(!scheduler.busy(), 15000);
    QCOMPARE(published, 1);
    QCOMPARE(arrival.complete(true).outcome, ArrivalRecalculation::Outcome::Ordinary);
}

void TrackTargetTest::arrivalRollbackRestoresAlternativesUntilNextResult()
{
    QTcpServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("routing.ini")), QSettings::IniFormat);
    RoutePlanner planner;
    planner.setSettings(settings);
    planner.setRoutingProvider(QStringLiteral("osrm"));
    planner.setOnlineRoutingUrl(QStringLiteral("http://127.0.0.1:%1/route/v1/").arg(server.serverPort()));
    const QGeoPositionInfo start(QGeoCoordinate(0, 0), QDateTime::currentDateTimeUtc());
    planner.beginTo({0.02, 0.01}, start);
    QTRY_VERIFY(server.hasPendingConnections());
    auto *initial = server.nextPendingConnection();
    QTRY_VERIFY(initial->canReadLine());
    const QByteArray alternatives = R"({"code":"Ok","routes":[{"distance":2500,"duration":250,"geometry":{"type":"LineString","coordinates":[[0,0],[0.02,0.01]]},"legs":[]},{"distance":2600,"duration":260,"geometry":{"type":"LineString","coordinates":[[0,0],[0.01,0.005],[0.02,0.01]]},"legs":[]}]})";
    initial->write("HTTP/1.1 200 OK\r\nContent-Length: " + QByteArray::number(alternatives.size())
                   + "\r\nConnection: close\r\n\r\n" + alternatives);
    initial->flush();
    QTRY_COMPARE(planner.state(), RoutePlanner::Ready);
    QCOMPARE(planner.routeAlternatives().size(), 2);
    planner.setRouteAlternativeIndex(1);
    QCOMPARE(planner.routeAlternativeIndex(), 1);
    QCOMPARE(planner.points(), (QList<QPointF>{{0, 0}, {0.01, 0.005}, {0.02, 0.01}}));
    // A calculation clear and an arrival rollback retain the transit selection;
    // only a newly installed full result resets it.
    planner.m_result.m_transitIndex = 1;

    planner.startGuidance();
    planner.updatePosition(QGeoPositionInfo(QGeoCoordinate(0.01, 0.01995), QDateTime::currentDateTimeUtc()));
    QVERIFY(planner.arrivalPending());
    planner.recalculateAfterArrival();
    QCOMPARE(planner.transitIndex(), 1);
    QTRY_VERIFY(server.hasPendingConnections());
    auto *failed = server.nextPendingConnection();
    QTRY_VERIFY(failed->canReadLine());
    failed->write("HTTP/1.1 500 Error\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
    failed->flush();
    QTRY_VERIFY(planner.arrivalPending());
    QVERIFY(!planner.arrivalError().isEmpty());
    QCOMPARE(planner.routeAlternatives().size(), 2);
    QCOMPARE(planner.routeAlternativeIndex(), 1);
    QCOMPARE(planner.transitIndex(), 1);
    QCOMPARE(planner.points(), (QList<QPointF>{{0, 0}, {0.01, 0.005}, {0.02, 0.01}}));

    planner.beginTo({0.02, 0.01}, start);
    QTRY_VERIFY(server.hasPendingConnections());
    auto *next = server.nextPendingConnection();
    QTRY_VERIFY(next->canReadLine());
    const QByteArray single = R"({"code":"Ok","routes":[{"distance":2500,"duration":250,"geometry":{"type":"LineString","coordinates":[[0,0],[0.02,0.01]]},"legs":[]}]})";
    next->write("HTTP/1.1 200 OK\r\nContent-Length: " + QByteArray::number(single.size())
                + "\r\nConnection: close\r\n\r\n" + single);
    next->flush();
    QTRY_COMPARE(planner.state(), RoutePlanner::Ready);
    QCOMPARE(planner.routeAlternativeIndex(), 0);
    QCOMPARE(planner.transitIndex(), 0);
    QVERIFY(planner.routeAlternatives().isEmpty());
}

void TrackTargetTest::calculationLifecyclePrioritizesArrivalRollback()
{
    CalculationLifecycle lifecycle;
    auto &scheduler = lifecycle.scheduler;
    QVERIFY(lifecycle.reroute.begin(false, true, true, false, false, false, scheduler));
    lifecycle.arrival.setPending(true);
    ArrivalRecalculation::Snapshot snapshot;
    snapshot.start = QPointF(1, 2);
    QVERIFY(lifecycle.arrival.begin(true, true, std::move(snapshot)));
    const auto completion = lifecycle.classifyCompletion(true);
    QCOMPARE(completion.outcome, CalculationLifecycle::Outcome::Rollback);
    QVERIFY(completion.previous.has_value());
    QCOMPARE(completion.previous->start, QPointF(1, 2));
    QCOMPARE(lifecycle.classifyCompletion(false).outcome, CalculationLifecycle::Outcome::Reroute);
}
