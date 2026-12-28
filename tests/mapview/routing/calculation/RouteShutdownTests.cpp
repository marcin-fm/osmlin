#include <OsmAndCore/QtExtensions.h>

#include "MapViewTest.h"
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
