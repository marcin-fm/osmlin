#include <OsmAndCore/QtExtensions.h>

#include "MapViewTest.h"
#include "mapview/TestSupport.h"
#include <QPromise>
#include "mapview/routing/TrackTargetTest.h"
#include "routing/RoutePlanner.h"

#include <QSettings>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QtTest>

void TrackTargetTest::joinsStalledProviderBeforeCoreRelease_data()
{
    QTest::addColumn<bool>("replace");
    QTest::newRow("stalled-response") << false;
    QTest::newRow("queued-replacement") << true;
}

void TrackTargetTest::joinsStalledProviderBeforeCoreRelease()
{
    QTcpServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath("routing.ini"), QSettings::IniFormat);
    auto planner = std::make_unique<RoutePlanner>();
    planner->setSettings(settings);
    planner->setRoutingProvider(QStringLiteral("osrm"));
    planner->setOnlineRoutingUrl(QStringLiteral("http://127.0.0.1:%1/route/v1/").arg(server.serverPort()));
    planner->m_planning.targets.m_start = {1, 2};
    planner->m_planning.targets.m_end = {3, 4};
    auto &scheduler = planner->m_calculationLifecycle.scheduler;
    QSignalSpy results(&scheduler, &RouteCalculationScheduler::resultReady);
    QSignalSpy replacements(&scheduler, &RouteCalculationScheduler::replacementRequested);
    planner->calculate();
    QTRY_VERIFY(server.hasPendingConnections());
    auto *socket = server.nextPendingConnection();
    QTRY_VERIFY(socket->canReadLine());
    QVERIFY(socket->readLine().startsWith("GET /route/v1/car/"));
    const auto progress = scheduler.progress();
    QVERIFY(progress && !progress->cancelled);
    QFETCH(bool, replace);
    if (replace)
        planner->calculate();
    QCOMPARE(progress->cancelled.load(), replace);
    QVERIFY(scheduler.busy());

    // No response and no GUI event processing during the join. The entire
    // teardown must fit within two seconds, well below the 15 s idle timeout.
    QElapsedTimer elapsed;
    elapsed.start();
    planner.reset();
    QVERIFY2(elapsed.elapsed() < 2000, qPrintable(QString::number(elapsed.elapsed())));
    QVERIFY(progress->cancelled.load());
    QTRY_COMPARE(socket->state(), QAbstractSocket::UnconnectedState);
    QCOMPARE(results.count(), 0);
    QCOMPARE(replacements.count(), 0);
    QVERIFY(!server.hasPendingConnections());
}

void TrackTargetTest::joinsOfflineWorkersBeforeCoreRelease()
{
    const QPointF start(24.159547, 56.92607);
    auto planner = std::make_unique<RoutePlanner>();
    planner->setMaps({MapViewTestSupport::testMap()});
    planner->m_planning.targets.m_start = start;
    planner->m_planning.targets.m_end = {24.169659, 56.923128};
    planner->calculate();
    auto &scheduler = planner->m_calculationLifecycle.scheduler;
    QVERIFY(scheduler.busy());
    QVERIFY(planner->canAvoidRoad());
    planner->avoidRoad(start, 5);
    QVERIFY(planner->m_avoidedRoads.pending());
    const auto routing = scheduler.progress();
    const auto lookup = planner->m_avoidedRoads.m_progress;
    QVERIFY(routing && lookup && routing != lookup);
    QVERIFY(!routing->cancelled && !lookup->cancelled);
    QElapsedTimer elapsed;
    elapsed.start();
    planner.reset();
    QVERIFY2(elapsed.elapsed() < 2000, qPrintable(QString::number(elapsed.elapsed())));
    QVERIFY(routing->cancelled && lookup->cancelled);
}

void TrackTargetTest::stopsLookupDuringAvailabilityChange()
{
    RoutePlanner planner;
    planner.setMaps({MapViewTestSupport::testMap()});
    QVERIFY(planner.canAvoidRoad());
    QSignalSpy changes(&planner, &RoutePlanner::canAvoidRoadChanged);
    connect(&planner, &RoutePlanner::canAvoidRoadChanged, &planner, &RoutePlanner::stopWorkers);
    planner.avoidRoad({24.159547, 56.92607}, 5);
    QCOMPARE(changes.size(), 1);
    auto &roads = planner.m_avoidedRoads;
    QVERIFY(!roads.pending());
    QVERIFY(roads.m_progress && roads.m_progress->cancelled);
    QVERIFY(!roads.m_roadLookup.future().isValid());
    planner.avoidRoad({24.169659, 56.923128}, 5);
    QCOMPARE(changes.size(), 1);
    QVERIFY(!roads.m_roadLookup.future().isValid());
}

void TrackTargetTest::destroysPlannerDuringAvailabilityChange()
{
    auto planner = std::make_unique<RoutePlanner>();
    planner->setMaps({MapViewTestSupport::testMap()});
    QVERIFY(planner->canAvoidRoad());
    connect(planner.get(), &RoutePlanner::canAvoidRoadChanged, this, [&] { planner.reset(); });
    planner->avoidRoad({24.159547, 56.92607}, 5);
    QVERIFY(!planner);
}

void TrackTargetTest::discardsLateWorkerResult()
{
    RouteCalculationScheduler scheduler;
    QSignalSpy results(&scheduler, &RouteCalculationScheduler::resultReady);
    QSignalSpy replacements(&scheduler, &RouteCalculationScheduler::replacementRequested);
    QPromise<RouteProvider::Route> response;
    response.start();
    const auto submit = [&] { return response.future(); };
    scheduler.schedule(RouteCalculationScheduler::Request::Replan, submit);
    scheduler.schedule(RouteCalculationScheduler::Request::Replan, submit);
    QVERIFY(scheduler.progress()->cancelled);
    scheduler.cancelPendingAndDiscard();
    response.addResult(RouteProvider::Route{});
    response.finish();
    QTRY_VERIFY(!scheduler.busy());
    QCOMPARE(results.count(), 0);
    QCOMPARE(replacements.count(), 0);
}
