#include <OsmAndCore/QtExtensions.h>

#include "MapViewTest.h"
#include "mapview/TestSupport.h"
#include <QPromise>
#include "mapview/routing/TrackTargetTest.h"
#include "routing/RoutePlanner.h"
#include "routing/measurement/MeasurementApproximation.h"
#include "routing/native/NativeProcess.h"
#include <cerrno>
#include <csignal>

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

extern QElapsedTimer routingShutdownTimer;

static void runShutdownWatchdog()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QProcess process;
    auto environment = QProcessEnvironment::systemEnvironment();
    environment.insert("OSMLIN_TEST_SHUTDOWN_DIR", directory.path());
    process.setProcessEnvironment(environment);
    process.setProcessChannelMode(QProcess::MergedChannels);
    process.start(QCoreApplication::applicationFilePath(),
                  {"--suite", "track-target-gui", "boundsShutdownThroughCoreRelease"});
    QVERIFY(process.waitForStarted());
    QByteArray trace;
    QElapsedTimer setup;
    setup.start();
    while (!trace.contains("shutdown started\n") && setup.elapsed() < 15000) {
        process.waitForReadyRead(100);
        trace += process.readAll();
        if (process.state() == QProcess::NotRunning)
            break;
    }
    const bool finished = trace.contains("shutdown started\n")
        && (process.state() == QProcess::NotRunning || process.waitForFinished(NativeProcess::shutdownBudgetMs));
    if (!finished) {
        if (process.state() != QProcess::NotRunning) {
            process.kill();
            process.waitForFinished();
        }
    }
    trace += process.readAll();
    QVERIFY2(finished && trace.contains("shutdown elapsed "), trace.constData());
    QVERIFY2(process.exitStatus() == QProcess::NormalExit && !process.exitCode(), trace.constData());
    const auto start = trace.indexOf("shutdown started\n");
    const auto joined = trace.indexOf("all children reaped\n");
    const auto release = trace.indexOf("before release\n");
    const auto done = trace.indexOf("after release\n");
    QVERIFY2(start >= 0 && joined > start && release > joined && done > release, trace.constData());
    qInfo().noquote() << trace;
}

void TrackTargetTest::boundsShutdownThroughCoreRelease()
{
    const auto directory = qEnvironmentVariable("OSMLIN_TEST_SHUTDOWN_DIR");
    if (directory.isEmpty()) {
        runShutdownWatchdog();
        return;
    }
    QThreadPool::globalInstance()->setMaxThreadCount(4);
    const QPointF start(24.159547, 56.92607), end(24.169659, 56.923128);
    const QList<QUrl> maps{MapViewTestSupport::testMap()};
    auto planner = std::make_unique<RoutePlanner>();
    planner->setMaps(maps);
    planner->m_planning.targets.m_start = start;
    planner->m_planning.targets.m_end = end;
    auto &scheduler = planner->m_calculationLifecycle.scheduler;
    QSignalSpy results(&scheduler, &RouteCalculationScheduler::resultReady);
    QSignalSpy replacements(&scheduler, &RouteCalculationScheduler::replacementRequested);
    planner->calculate();
    planner->avoidRoad(start, 5);
    MeasurementApproximation approximation(MeasurementApproximation::Function{});
    approximation.start({{{start, end}}, maps, QStringLiteral("car"), 100, {}, 0});
    const QDir markers(directory);
    QTRY_COMPARE(markers.entryList({"*.ready"}).size(), 3);
    QSet<int> operations;
    QList<int> children;
    for (const auto &name : markers.entryList({"*.ready"})) {
        QFile marker(markers.filePath(name));
        QVERIFY(marker.open(QIODevice::ReadOnly));
        const auto data = marker.readAll();
        QVERIFY(!data.isEmpty());
        operations.insert(data.toInt());
        children.append(name.section('.', 0, 0).toInt());
    }
    QCOMPARE(operations, (QSet<int>{0, 2, 3})); // Road, Calculate, Measure
    QVERIFY(scheduler.busy() && planner->m_avoidedRoads.pending() && approximation.running());
    routingShutdownTimer.start();
    fputs("shutdown started\n", stderr);
    planner->calculate(); // Queue replacement while the first calculation cannot return.
    QVERIFY(scheduler.progress()->cancelled);
    approximation.cancel();
    planner.reset();
    approximation.waitForFinished();
    for (const auto child : children) {
        QVERIFY(child > 1);
        const auto status = ::kill(child, 0);
        const auto error = errno;
        QVERIFY(status == -1 && error == ESRCH);
    }
    QCOMPARE(results.count(), 0);
    QCOMPARE(replacements.count(), 0);
    fputs("all children reaped\n", stderr);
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
