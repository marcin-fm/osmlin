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

namespace {
enum class AdmissionBoundary { ResumePending, State, Route, RouteEdge };
}
Q_DECLARE_METATYPE(AdmissionBoundary)

void TrackTargetTest::supersededCalculationAdmission_data()
{
    QTest::addColumn<AdmissionBoundary>("boundary");
    QTest::addColumn<bool>("replace");
    QTest::addColumn<bool>("busy");
    const struct { const char *name; AdmissionBoundary boundary; } boundaries[] = {
        {"resume-pending", AdmissionBoundary::ResumePending},
        {"calculating-state", AdmissionBoundary::State},
        {"route", AdmissionBoundary::Route},
        {"route-edge", AdmissionBoundary::RouteEdge},
    };
    for (const auto &entry : boundaries) {
        for (bool replace : {false, true}) {
            for (bool busy : {false, true}) {
                const QByteArray name = QByteArray(entry.name) + (replace ? "-replace" : "-clear")
                    + (busy ? "-busy" : "-idle");
                QTest::newRow(name.constData()) << entry.boundary << replace << busy;
            }
        }
    }
}

void TrackTargetTest::supersededCalculationAdmission()
{
    QFETCH(AdmissionBoundary, boundary);
    QFETCH(bool, replace);
    QFETCH(bool, busy);
    QTcpServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath("routing.ini"), QSettings::IniFormat);
    RoutePlanner planner;
    planner.setSettings(settings);
    planner.setRoutingProvider(QStringLiteral("osrm"));
    planner.setOnlineRoutingUrl(QStringLiteral("http://127.0.0.1:%1/route/v1/").arg(server.serverPort()));
    planner.m_planning.targets.m_start = {1, 2};
    planner.m_planning.targets.m_end = {3, 4};
    if (boundary == AdmissionBoundary::RouteEdge) {
        planner.m_calculationLifecycle.finishInitialization(false);
        planner.m_presentation.setEdge(0);
    }
    QPromise<RouteProvider::Route> pending;
    pending.start();
    if (busy)
        planner.m_calculationLifecycle.scheduler.schedule(RouteCalculationScheduler::Request::Replan,
            [&] { return pending.future(); });
    bool reentered = false;
    auto act = [&] {
        if (reentered)
            return;
        reentered = true;
        planner.clear();
        if (replace) {
            planner.m_planning.targets.m_start = {11, 12};
            planner.m_planning.targets.m_end = {13, 14};
            planner.calculate();
        }
    };
    switch (boundary) {
    case AdmissionBoundary::ResumePending:
        connect(&planner, &RoutePlanner::resumePendingChanged, this, act);
        break;
    case AdmissionBoundary::State:
        connect(&planner, &RoutePlanner::stateChanged, this, [&] {
            if (planner.state() == RoutePlanner::Calculating)
                act();
        });
        break;
    case AdmissionBoundary::Route:
        connect(&planner, &RoutePlanner::routeChanged, this, act);
        break;
    case AdmissionBoundary::RouteEdge:
        connect(&planner, &RoutePlanner::routeEdgeChanged, this, act);
        break;
    }
    planner.calculate();
    QVERIFY(reentered);
    if (busy) {
        pending.addResult(RouteProvider::Route{});
        pending.finish();
    }
    if (replace) {
        QTRY_VERIFY_WITH_TIMEOUT(server.hasPendingConnections(), 15000);
        auto *socket = server.nextPendingConnection();
        QTRY_VERIFY_WITH_TIMEOUT(socket->canReadLine(), 15000);
        QCOMPARE(QUrl::fromEncoded(socket->readLine().split(' ').at(1)).path(),
                 QStringLiteral("/route/v1/car/11.000000,12.000000;13.000000,14.000000"));
        socket->write("HTTP/1.1 500 Error\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
        socket->flush();
        QTRY_COMPARE_WITH_TIMEOUT(planner.state(), RoutePlanner::Failed, 15000);
        QTRY_VERIFY_WITH_TIMEOUT(!planner.m_calculationLifecycle.scheduler.busy(), 15000);
        QVERIFY(!server.hasPendingConnections());
    } else {
        if (busy)
            QTRY_VERIFY_WITH_TIMEOUT(!planner.m_calculationLifecycle.scheduler.busy(), 15000);
        QTest::qWait(100);
        QVERIFY(!server.hasPendingConnections());
        QCOMPARE(planner.state(), RoutePlanner::Idle);
    }
    disconnect(&planner, nullptr, this, nullptr);
}

void TrackTargetTest::calculationAdmissionReadsObserverChanges_data()
{
    QTest::addColumn<bool>("stateBoundary");
    QTest::newRow("state") << true;
    QTest::newRow("route") << false;
}

void TrackTargetTest::calculationAdmissionReadsObserverChanges()
{
    QFETCH(bool, stateBoundary);
    QTcpServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath("routing.ini"), QSettings::IniFormat);
    RoutePlanner planner;
    planner.setSettings(settings);
    planner.setRoutingProvider(QStringLiteral("osrm"));
    planner.setOnlineRoutingUrl(QStringLiteral("http://127.0.0.1:%1/old/").arg(server.serverPort()));
    planner.m_planning.targets.m_start = {1, 2};
    planner.m_planning.targets.m_end = {3, 4};
    bool changed = false;
    auto changeInputs = [&] {
        if (changed)
            return;
        changed = true;
        planner.m_planning.targets.m_start = {11, 12};
        planner.m_planning.targets.m_end = {15, 16};
        planner.m_planning.targets.m_stops = {{13, 14}};
        settings.setValue("routing/osrmUrl/car",
                          QStringLiteral("http://127.0.0.1:%1/current/").arg(server.serverPort()));
    };
    if (stateBoundary) {
        connect(&planner, &RoutePlanner::stateChanged, this, [&] {
            if (planner.state() == RoutePlanner::Calculating)
                changeInputs();
        });
    } else {
        connect(&planner, &RoutePlanner::routeChanged, this, changeInputs);
    }
    planner.calculate();
    QVERIFY(changed);
    QTRY_VERIFY_WITH_TIMEOUT(server.hasPendingConnections(), 15000);
    auto *socket = server.nextPendingConnection();
    QTRY_VERIFY_WITH_TIMEOUT(socket->canReadLine(), 15000);
    QCOMPARE(QUrl::fromEncoded(socket->readLine().split(' ').at(1)).path(),
             QStringLiteral("/current/car/11.000000,12.000000;13.000000,14.000000;15.000000,16.000000"));
    socket->write("HTTP/1.1 500 Error\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
    socket->flush();
    QTRY_COMPARE_WITH_TIMEOUT(planner.state(), RoutePlanner::Failed, 15000);
    QVERIFY(!server.hasPendingConnections());
}

void TrackTargetTest::deletedDuringCalculationAdmission_data()
{
    QTest::addColumn<AdmissionBoundary>("boundary");
    QTest::newRow("resume-pending") << AdmissionBoundary::ResumePending;
    QTest::newRow("calculating-state") << AdmissionBoundary::State;
    QTest::newRow("route") << AdmissionBoundary::Route;
    QTest::newRow("route-edge") << AdmissionBoundary::RouteEdge;
}

void TrackTargetTest::deletedDuringCalculationAdmission()
{
    QFETCH(AdmissionBoundary, boundary);
    QPointer<RoutePlanner> planner = new RoutePlanner;
    auto destroy = [&] { delete planner.data(); };
    switch (boundary) {
    case AdmissionBoundary::ResumePending:
        connect(planner, &RoutePlanner::resumePendingChanged, this, destroy);
        break;
    case AdmissionBoundary::State:
        connect(planner, &RoutePlanner::stateChanged, this, destroy);
        break;
    case AdmissionBoundary::Route:
        connect(planner, &RoutePlanner::routeChanged, this, destroy);
        break;
    case AdmissionBoundary::RouteEdge:
        planner->m_calculationLifecycle.finishInitialization(false);
        planner->m_presentation.setEdge(0);
        connect(planner, &RoutePlanner::routeEdgeChanged, this, destroy);
        break;
    }
    planner->calculate();
    QVERIFY(!planner);
}

void TrackTargetTest::rerouteSuccessObserverTakeover_data()
{
    QTest::addColumn<int>("boundary");
    QTest::addColumn<int>("action");
    const char *names[] = {"edge", "stop-speaking", "success", "route"};
    const char *actions[] = {"clear", "replace", "delete"};
    for (int boundary = 0; boundary < 4; ++boundary) {
        for (int action = 0; action < 3; ++action) {
            const auto name = QByteArray(names[boundary]) + "-" + actions[action];
            QTest::newRow(name.constData()) << boundary << action;
        }
    }
}

void TrackTargetTest::rerouteSuccessObserverTakeover()
{
    QFETCH(int, boundary);
    QFETCH(int, action);
    QPointer<RoutePlanner> planner = new RoutePlanner;
    planner->m_state = RoutePlanner::Ready;
    planner->m_calculationLifecycle.finishInitialization(false);
    planner->m_presentation.setEdge(0);
    planner->m_result.m_route.points = {{0, 0}, {0, 0.02}};
    auto result = planner->m_result.m_route;
    bool taken = false;
    bool completed = false;
    int staleSignals = 0;
    auto takeover = [&] {
        if (taken)
            return;
        taken = true;
        if (action == 2)
            delete planner.data();
        else if (action == 1)
            planner->beginFrom({1, 2});
        else
            planner->clear();
        completed = true;
    };
    using Signal = void (RoutePlanner::*)();
    const Signal notifications[] = {&RoutePlanner::routeEdgeChanged, &RoutePlanner::stopSpeaking,
                                    &RoutePlanner::routeCalculationSucceeded, &RoutePlanner::routeChanged};
    // Observe the triggering emission before the takeover runs. Any later
    // emission after takeover has completed belongs to stale continuation.
    for (auto signal : notifications)
        connect(planner, signal, this, [&] { if (completed) ++staleSignals; });
    connect(planner, notifications[boundary], this, takeover);
    planner->finishReroute(result);
    QVERIFY(taken);
    QVERIFY(completed);
    QCOMPARE(staleSignals, 0);
    if (action == 2) {
        QVERIFY(!planner);
    } else {
        QVERIFY(planner);
        QCOMPARE(planner->state(), action == 1 ? RoutePlanner::PickDestination : RoutePlanner::Idle);
        QVERIFY(!planner->guiding());
        delete planner.data();
    }
}

void TrackTargetTest::rerouteSuccessNotificationOrder()
{
    RoutePlanner planner;
    planner.m_state = RoutePlanner::Ready;
    planner.m_calculationLifecycle.finishInitialization(false);
    planner.m_presentation.setEdge(0);
    planner.m_result.m_route.points = {{0, 0}, {0, 0.02}};
    QStringList events;
    connect(&planner, &RoutePlanner::routeEdgeChanged, this, [&] { events << "edge"; });
    connect(&planner, &RoutePlanner::stopSpeaking, this, [&] { events << "stop"; });
    connect(&planner, &RoutePlanner::routeCalculationSucceeded, this, [&] { events << "success"; });
    connect(&planner, &RoutePlanner::routeChanged, this, [&] { events << "route"; });
    planner.finishReroute(planner.m_result.m_route);
    QCOMPARE(events, QStringList({"edge", "stop", "success", "route"}));
}

void TrackTargetTest::rerouteSpeechObserverTakeover()
{
    for (const auto &provider : {QStringLiteral("auto"), QStringLiteral("recorded:en_0.voice.zip")}) {
        for (bool destroy : {false, true}) {
            QPointer<RoutePlanner> planner = new RoutePlanner;
            planner->setAvailableVoiceEngines({QStringLiteral("recorded:en_0.voice.zip")});
            planner->setVoiceProvider(provider);
            QCOMPARE(planner->voiceProvider(), provider);
            planner->setVoiceMuted(false);
            planner->setSpokenWarning(RoutePlanner::RouteRecalculation, true);
            planner->m_state = RoutePlanner::Ready;
            planner->m_calculationLifecycle.finishInitialization(false);
            planner->m_result.m_route.points = {{0, 0}, {0, 0.02}};
            planner->m_result.m_route.distance = 100;
            planner->m_progressSession.latestFix() =
                QGeoPositionInfo(QGeoCoordinate(0, 0), QDateTime::fromMSecsSinceEpoch(100000));
            const auto result = planner->m_result.m_route;
            bool spoken = false;
            bool completed = false;
            int textSignals = 0;
            int commandSignals = 0;
            int staleSignals = 0;
            connect(planner, &RoutePlanner::speak, this, [&](const QString &) {
                ++textSignals;
                if (completed) ++staleSignals;
            });
            connect(planner, &RoutePlanner::speakCommands, this, [&](const QString &, const QVariantList &) {
                ++commandSignals;
                if (completed) ++staleSignals;
            });
            connect(planner, &RoutePlanner::guidanceChanged, this, [&] {
                if (completed) ++staleSignals;
            });
            connect(planner, &RoutePlanner::measuredRouteProgress, this, [&](const QGeoPositionInfo &) {
                if (completed) ++staleSignals;
            });
            auto takeover = [&] {
                spoken = true;
                if (destroy)
                    delete planner.data();
                else
                    planner->clear();
                completed = true;
            };
            connect(planner, &RoutePlanner::speak, this, [&](const QString &) { takeover(); });
            connect(planner, &RoutePlanner::speakCommands, this,
                    [&](const QString &, const QVariantList &) { takeover(); });
            planner->finishReroute(result);
            QVERIFY(spoken);
            QCOMPARE(textSignals, provider == QStringLiteral("auto") ? 1 : 0);
            QCOMPARE(commandSignals, provider == QStringLiteral("auto") ? 0 : 1);
            QCOMPARE(staleSignals, 0);
            if (destroy)
                QVERIFY(!planner);
            else {
                QVERIFY(planner);
                QCOMPARE(planner->state(), RoutePlanner::Idle);
                delete planner.data();
            }
        }
    }
}

void TrackTargetTest::rerouteFailurePositionObserverTakeover()
{
    for (bool destroy : {false, true}) {
        QPointer<RoutePlanner> planner = new RoutePlanner;
        planner->m_state = RoutePlanner::Ready;
        planner->m_result.m_route.points = {{0, 0}, {0.003, 0}};
        planner->setVoiceMuted(true);
        planner->startGuidance();
        planner->m_presentation.setEdge(-1);
        planner->m_progressSession.latestFix() =
            QGeoPositionInfo(QGeoCoordinate(0, 0.001), QDateTime::currentDateTimeUtc());
        bool taken = false;
        int failures = 0;
        connect(planner, &RoutePlanner::rerouteFailed, this, [&](const QString &) { ++failures; });
        connect(planner, &RoutePlanner::routeEdgeChanged, this, [&] {
            if (taken)
                return;
            taken = true;
            if (destroy)
                delete planner.data();
            else
                planner->clear();
        });
        RouteProvider::Route failure;
        failure.error = QStringLiteral("failure");
        planner->finishReroute(failure);
        QVERIFY(taken);
        QCOMPARE(failures, 0);
        if (destroy)
            QVERIFY(!planner);
        else {
            QVERIFY(planner);
            QCOMPARE(planner->state(), RoutePlanner::Idle);
            delete planner.data();
        }
    }
}

void TrackTargetTest::failedResultChangeDestinationSupersedesPublication()
{
    RoutePlanner planner;
    QPromise<RouteProvider::Route> pending;
    pending.start();
    planner.m_state = RoutePlanner::Calculating;
    planner.m_calculationLifecycle.scheduler.schedule(RouteCalculationScheduler::Request::Replan,
        [&] { return pending.future(); });
    int routes = 0;
    int targets = 0;
    connect(&planner, &RoutePlanner::routeChanged, this, [&] { ++routes; });
    connect(&planner, &RoutePlanner::nextTargetChanged, this, [&] { ++targets; });
    connect(&planner, &RoutePlanner::stateChanged, this, [&] {
        if (planner.state() == RoutePlanner::Failed)
            planner.changeDestination();
    });
    RouteProvider::Route failed;
    failed.error = QStringLiteral("failed");
    pending.addResult(failed);
    pending.finish();
    QTRY_COMPARE_WITH_TIMEOUT(planner.state(), RoutePlanner::PickDestination, 15000);
    QCOMPARE(routes, 0);
    QCOMPARE(targets, 0);
}

void TrackTargetTest::quickActionInitializationSupersedesPublication()
{
    RoutePlanner planner;
    QPromise<RouteProvider::Route> pending;
    pending.start();
    planner.m_state = RoutePlanner::Calculating;
    planner.m_calculationLifecycle.retargetGuidance(true);
    planner.m_progressSession.latestFix() = QGeoPositionInfo(QGeoCoordinate(1, 2), QDateTime::currentDateTimeUtc());
    planner.m_calculationLifecycle.scheduler.schedule(RouteCalculationScheduler::Request::Replan,
        [&] { return pending.future(); });
    int guidanceRoutes = 0;
    bool cleared = false;
    const QGeoPositionInfo replacement(QGeoCoordinate(3, 4), QDateTime::currentDateTimeUtc());
    connect(&planner, &RoutePlanner::guidanceRouteChanged, this, [&] { ++guidanceRoutes; });
    connect(&planner, &RoutePlanner::guidanceChanged, this, [&] {
        if (!cleared && planner.m_calculationLifecycle.live().paused()) {
            cleared = true;
            planner.clear();
            planner.m_progressSession.latestFix() = replacement;
        }
    });
    pending.addResult(RouteProvider::Route{});
    pending.finish();
    QTRY_VERIFY_WITH_TIMEOUT(cleared, 15000);
    QCOMPARE(planner.state(), RoutePlanner::Idle);
    QCOMPARE(guidanceRoutes, 0);
    QCOMPARE(planner.m_progressSession.latestFix(), replacement);
}

void TrackTargetTest::quickActionInitializationDeletionStopsPublication()
{
    for (int boundary = 0; boundary < 3; ++boundary) {
        QPointer<RoutePlanner> planner = new RoutePlanner;
        QPromise<RouteProvider::Route> pending;
        pending.start();
        planner->m_state = RoutePlanner::Calculating;
        planner->m_calculationLifecycle.retargetGuidance(true);
        planner->m_progressSession.latestFix() = QGeoPositionInfo(QGeoCoordinate(1, 2), QDateTime::currentDateTimeUtc());
        planner->m_calculationLifecycle.scheduler.schedule(RouteCalculationScheduler::Request::Replan,
            [&] { return pending.future(); });
        connect(planner, &RoutePlanner::stopSpeaking, this, [&] {
            if (boundary == 0)
                delete planner.data();
        });
        connect(planner, &RoutePlanner::guidanceChanged, this, [&] {
            if (boundary == 1)
                delete planner.data();
        });
        connect(planner, &RoutePlanner::guidanceRouteChanged, this, [&] {
            if (boundary == 2)
                delete planner.data();
        });
        pending.addResult(RouteProvider::Route{});
        pending.finish();
        QTRY_VERIFY_WITH_TIMEOUT(!planner, 15000);
    }
}

void TrackTargetTest::ordinaryResultStopsAfterDeletion()
{
    for (int boundary = 0; boundary < 4; ++boundary) {
        QPointer<RoutePlanner> planner = new RoutePlanner;
        QPromise<RouteProvider::Route> pending;
        pending.start();
        planner->m_state = RoutePlanner::Calculating;
        planner->m_calculationLifecycle.scheduler.schedule(RouteCalculationScheduler::Request::Replan,
            [&] { return pending.future(); });
        int targets = 0;
        connect(planner, &RoutePlanner::stateChanged, this, [&] {
            if (boundary == 0 && planner && planner->state() == RoutePlanner::Ready)
                delete planner.data();
        });
        connect(planner, &RoutePlanner::routeCalculationSucceeded, this, [&] {
            if (boundary == 1)
                delete planner.data();
        });
        connect(planner, &RoutePlanner::nextTargetChanged, this, [&] {
            if (++targets == (boundary == 2 ? 1 : 2) && boundary >= 2)
                delete planner.data();
        });
        pending.addResult(RouteProvider::Route{});
        pending.finish();
        QTRY_VERIFY_WITH_TIMEOUT(!planner, 15000);
    }
}

void TrackTargetTest::ordinaryResultPreservesReplacementIntent()
{
    for (bool failure : {false, true}) {
        for (int boundary = 0; boundary < (failure ? 3 : 4); ++boundary) {
            RoutePlanner planner;
            QPromise<RouteProvider::Route> pending;
            pending.start();
            planner.m_state = RoutePlanner::Calculating;
            planner.m_calculationLifecycle.scheduler.schedule(RouteCalculationScheduler::Request::Replan,
                [&] { return pending.future(); });
            bool replaced = false;
            int targets = 0;
            auto replace = [&] {
                if (replaced)
                    return;
                replaced = true;
                planner.clear();
                planner.m_calculationLifecycle.retargetGuidance(true);
            };
            connect(&planner, &RoutePlanner::stateChanged, this, [&] {
                if (boundary == 0 && (planner.state() == RoutePlanner::Ready || planner.state() == RoutePlanner::Failed))
                    replace();
            });
            connect(&planner, &RoutePlanner::routeCalculationSucceeded, this, [&] {
                if (!failure && boundary == 1)
                    replace();
            });
            connect(&planner, &RoutePlanner::nextTargetChanged, this, [&] {
                const int targetBoundary = failure ? boundary : boundary - 1;
                if (++targets == targetBoundary && targetBoundary > 0)
                    replace();
            });
            RouteProvider::Route result;
            if (failure)
                result.error = QStringLiteral("failed");
            pending.addResult(result);
            pending.finish();
            QTRY_VERIFY_WITH_TIMEOUT(replaced, 15000);
            QCOMPARE(planner.state(), RoutePlanner::Idle);
            QVERIFY(planner.m_calculationLifecycle.resumingGuidance());
            QVERIFY(planner.m_calculationLifecycle.quickActionGuidance());
            QVERIFY(planner.m_calculationLifecycle.guidanceIntentPaused());
            disconnect(&planner, nullptr, this, nullptr);
        }
    }
}

void TrackTargetTest::ordinaryResultNotificationOrder()
{
    for (bool failure : {false, true}) {
        RoutePlanner planner;
        QPromise<RouteProvider::Route> pending;
        pending.start();
        planner.m_state = RoutePlanner::Calculating;
        planner.m_calculationLifecycle.scheduler.schedule(RouteCalculationScheduler::Request::Replan,
            [&] { return pending.future(); });
        QStringList events;
        connect(&planner, &RoutePlanner::stateChanged, this, [&] { events << QStringLiteral("state"); });
        connect(&planner, &RoutePlanner::routeCalculationSucceeded, this, [&] { events << QStringLiteral("success"); });
        connect(&planner, &RoutePlanner::routeChanged, this, [&] { events << QStringLiteral("route"); });
        connect(&planner, &RoutePlanner::nextTargetChanged, this, [&] { events << QStringLiteral("target"); });
        RouteProvider::Route result;
        if (failure)
            result.error = QStringLiteral("failed");
        pending.addResult(result);
        pending.finish();
        QTRY_COMPARE_WITH_TIMEOUT(events.size(), failure ? 4 : 5, 15000);
        QCOMPARE(events, failure ? QStringList({"state", "target", "route", "target"})
                                 : QStringList({"state", "success", "target", "route", "target"}));
        disconnect(&planner, nullptr, this, nullptr);
    }
}

void TrackTargetTest::queuedCalculationUsesCurrentRequest()
{
    QTcpServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath("routing.ini"), QSettings::IniFormat);
    settings.setValue("routing/provider/bicycle", "osrm");
    settings.setValue("routing/osrmUrl/bicycle",
                      QStringLiteral("http://127.0.0.1:%1/current/").arg(server.serverPort()));
    settings.setValue("routing/osrmVehicle/bicycle", "bike");
    RoutePlanner planner;
    planner.setSettings(settings);
    planner.m_state = RoutePlanner::Calculating;
    planner.m_planning.targets.m_start = {1, 2};
    planner.m_planning.targets.m_end = {3, 4};
    QPromise<RouteProvider::Route> pending;
    pending.start();
    planner.m_calculationLifecycle.scheduler.schedule(RouteCalculationScheduler::Request::Replan,
        [&] { return pending.future(); });
    planner.startCalculation();
    planner.m_calculationLifecycle.scheduler.discardCurrent();
    planner.m_profileTransaction.commitRouter(QStringLiteral("bicycle"));
    planner.m_planning.targets.m_start = {11, 12};
    planner.m_planning.targets.m_end = {15, 16};
    planner.m_planning.targets.m_stops = {{13, 14}};
    QStringList events;
    connect(&planner, &RoutePlanner::routeChanged, this, [&] { events << "route"; });
    connect(&planner, &RoutePlanner::stateChanged, this, [&] { events << "state"; });
    connect(&planner, &RoutePlanner::nextTargetChanged, this, [&] { events << "target"; });
    connect(&planner.m_calculationLifecycle.scheduler, &RouteCalculationScheduler::replacementRequested, this,
            [&] { events << "replacement"; });
    pending.addResult(RouteProvider::Route{});
    pending.finish();
    QTRY_VERIFY_WITH_TIMEOUT(server.hasPendingConnections(), 15000);
    auto *socket = server.nextPendingConnection();
    QTRY_VERIFY_WITH_TIMEOUT(socket->canReadLine(), 15000);
    const auto url = QUrl::fromEncoded(socket->readLine().split(' ').at(1));
    QCOMPARE(url.path(), QStringLiteral("/current/bike/11.000000,12.000000;13.000000,14.000000;15.000000,16.000000"));
    QCOMPARE(QUrlQuery(url).queryItemValue("steps"), QStringLiteral("true"));
    QCOMPARE(events, QStringList({"target", "route", "replacement"}));
    socket->write("HTTP/1.1 500 Error\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
    socket->flush();
    QTRY_COMPARE_WITH_TIMEOUT(planner.state(), RoutePlanner::Failed, 15000);
    QCOMPARE(events, QStringList({"target", "route", "replacement", "state", "target", "route", "target"}));
}

void TrackTargetTest::clearingQueuedCalculationCancelsReplacement()
{
    RoutePlanner planner;
    QPromise<RouteProvider::Route> pending;
    pending.start();
    planner.m_calculationLifecycle.scheduler.schedule(RouteCalculationScheduler::Request::Replan,
        [&] { return pending.future(); });
    planner.startCalculation();
    QStringList events;
    connect(&planner.m_calculationLifecycle.scheduler, &RouteCalculationScheduler::replacementRequested, this,
            [&] { events << "replacement"; });
    connect(&planner.m_calculationLifecycle.scheduler, &RouteCalculationScheduler::resultReady, this,
            [&](const RouteProvider::Route &) { events << "result"; });
    planner.clear();
    pending.addResult(RouteProvider::Route{});
    pending.finish();
    QTRY_VERIFY_WITH_TIMEOUT(!planner.m_calculationLifecycle.scheduler.busy(), 15000);
    QCOMPARE(events, QStringList());
    QCOMPARE(planner.m_calculationLifecycle.scheduler.generation(), quint64(1));
    QCOMPARE(planner.state(), RoutePlanner::Idle);
}

void TrackTargetTest::clearDuringReplacementDispatchStopsAdmission()
{
    RoutePlanner planner;
    QPromise<RouteProvider::Route> pending;
    pending.start();
    planner.m_state = RoutePlanner::Calculating;
    planner.m_calculationLifecycle.scheduler.schedule(RouteCalculationScheduler::Request::Replan,
        [&] { return pending.future(); });
    planner.startCalculation();
    bool cleared = false;
    int successes = 0, failedStates = 0;
    connect(&planner, &RoutePlanner::routeCalculationSucceeded, this, [&] { ++successes; });
    connect(&planner, &RoutePlanner::stateChanged, this, [&] {
        if (planner.state() == RoutePlanner::Failed)
            ++failedStates;
    });
    connect(&planner, &RoutePlanner::resumePendingChanged, this, [&] {
        if (cleared)
            return;
        cleared = true;
        QVERIFY(!planner.m_calculationLifecycle.scheduler.busy());
        QCOMPARE(planner.m_calculationLifecycle.scheduler.generation(), quint64(1));
        planner.clear();
    });
    RouteProvider::Route stale;
    stale.error = QStringLiteral("stale failure");
    pending.addResult(stale);
    pending.finish();
    QTRY_VERIFY_WITH_TIMEOUT(cleared, 15000);
    QCOMPARE(planner.state(), RoutePlanner::Idle);
    QVERIFY(!planner.m_calculationLifecycle.scheduler.busy());
    QCOMPARE(planner.m_calculationLifecycle.scheduler.generation(), quint64(1));
    QCOMPARE(successes, 0);
    QCOMPARE(failedStates, 0);
}

void TrackTargetTest::deletionDuringReplacementDispatchStopsAdmission()
{
    QPointer<RoutePlanner> planner = new RoutePlanner;
    QPromise<RouteProvider::Route> pending;
    pending.start();
    planner->m_state = RoutePlanner::Calculating;
    planner->m_calculationLifecycle.scheduler.schedule(RouteCalculationScheduler::Request::Replan,
        [&] { return pending.future(); });
    planner->startCalculation();
    bool entered = false, idleAtDispatch = false;
    quint64 generationAtDispatch = 0;
    int successes = 0, failedStates = 0;
    connect(planner, &RoutePlanner::routeCalculationSucceeded, this, [&] { ++successes; });
    connect(planner, &RoutePlanner::stateChanged, this, [&] {
        if (planner && planner->state() == RoutePlanner::Failed)
            ++failedStates;
    });
    connect(planner, &RoutePlanner::resumePendingChanged, this, [&] {
        entered = true;
        idleAtDispatch = !planner->m_calculationLifecycle.scheduler.busy();
        generationAtDispatch = planner->m_calculationLifecycle.scheduler.generation();
        delete planner.data();
    });
    RouteProvider::Route stale;
    stale.error = QStringLiteral("stale failure");
    pending.addResult(stale);
    pending.finish();
    QTRY_VERIFY_WITH_TIMEOUT(entered, 15000);
    QVERIFY(!planner);
    QVERIFY(idleAtDispatch);
    QCOMPARE(generationAtDispatch, quint64(1));
    QCOMPARE(successes, 0);
    QCOMPARE(failedStates, 0);
}

void MapViewTest::observesQueuedCalculationDuringStopGuidanceReentry()
{
    {
    RoutePlanner planner;
    QPromise<RouteProvider::Route> pending;
    pending.start();
    planner.m_state = RoutePlanner::Calculating;
    planner.m_calculationLifecycle.scheduler.m_busy = true;
    planner.m_calculationLifecycle.scheduler.m_worker.setFuture(pending.future());
    int successes = 0;
    bool cleared = false;
    connect(&planner, &RoutePlanner::routeCalculationSucceeded, &planner, [&] { ++successes; });
    connect(&planner, &RoutePlanner::stateChanged, &planner, [&] {
        if (!cleared && planner.state() == RoutePlanner::Ready) {
            cleared = true;
            planner.clear();
        }
    });
    pending.addResult(RouteProvider::Route{});
    pending.finish();
    QTRY_VERIFY_WITH_TIMEOUT(cleared, 15000);
    QCOMPARE(planner.state(), RoutePlanner::Idle);
    QCOMPARE(successes, 0);
    }

    RoutePlanner planner;
    QPromise<RouteProvider::Route> pending;
    pending.start();
    planner.m_calculationLifecycle.scheduler.m_busy = true;
    using Completion = RouteCalculationScheduler::Completion;
    planner.m_calculationLifecycle.scheduler.m_completion = Completion::Replace;
    planner.m_calculationLifecycle.scheduler.m_worker.setFuture(pending.future());
    bool observedQueued = false;
    bool observedIdle = false;
    bool reentered = false;
    connect(&planner, &RoutePlanner::resumePendingChanged, &planner, [&] {
        if (reentered)
            return;
        reentered = true;
        observedQueued = planner.m_calculationLifecycle.scheduler.m_completion == Completion::Replace;
        observedIdle = !planner.m_calculationLifecycle.scheduler.m_busy;
        planner.clear();
    });
    RouteProvider::Route result;
    result.error = QStringLiteral("old result");
    pending.addResult(result);
    pending.finish();
    QTRY_VERIFY_WITH_TIMEOUT(reentered, 15000);
    QVERIFY(observedQueued);
    QVERIFY(observedIdle);
    QCOMPARE(planner.m_calculationLifecycle.scheduler.m_generation, quint64(0));
    QVERIFY(planner.m_calculationLifecycle.scheduler.m_completion != Completion::Replace);
    QTRY_VERIFY_WITH_TIMEOUT(!planner.m_calculationLifecycle.scheduler.m_busy, 15000);
    QCOMPARE(planner.state(), RoutePlanner::Idle);
}

void MapViewTest::distinguishesPausedAndClearedQueuedCalculations()
{
    for (bool clear : {false, true}) {
        RoutePlanner planner;
        QPromise<RouteProvider::Route> pending;
        pending.start();
        planner.m_calculationLifecycle.scheduler.m_busy = true;
        using Completion = RouteCalculationScheduler::Completion;
        planner.m_calculationLifecycle.scheduler.m_completion = Completion::Replace;
        planner.m_calculationLifecycle.reroute.m_active = true;
        planner.m_calculationLifecycle.finishInitialization(false);
        planner.m_calculationLifecycle.scheduler.m_worker.setFuture(pending.future());
        if (clear)
            planner.clear();
        else
            planner.pauseGuidance();
        QVERIFY(planner.m_calculationLifecycle.scheduler.m_completion != Completion::Publish);
        QCOMPARE(planner.m_calculationLifecycle.scheduler.m_completion, clear ? Completion::Discard : Completion::Replace);
        RouteProvider::Route result;
        result.error = QStringLiteral("old result");
        pending.addResult(result);
        pending.finish();
        QTRY_VERIFY_WITH_TIMEOUT(!planner.m_calculationLifecycle.scheduler.m_busy, 15000);
        QCOMPARE(planner.m_calculationLifecycle.scheduler.m_generation, quint64(clear ? 0 : 1));
        if (clear)
            QCOMPARE(planner.state(), RoutePlanner::Idle);
    }
}

void MapViewTest::coalescesRouteCalculationsAndRestartsOnCompletion()
{
    CalculationLifecycle lifecycle;
    auto &scheduler = lifecycle.scheduler;
    QPromise<RouteProvider::Route> first;
    QPromise<RouteProvider::Route> second;
    first.start();
    second.start();
    int factories = 0;
    int replacements = 0;
    int results = 0;
    connect(&scheduler, &RouteCalculationScheduler::replacementRequested, &scheduler, [&] {
        ++replacements;
        lifecycle.scheduler.schedule(RouteCalculationScheduler::Request::Replan,
            [&] { ++factories; return second.future(); });
    });
    connect(&scheduler, &RouteCalculationScheduler::resultReady, &scheduler,
            [&](const RouteProvider::Route &) { ++results; });
    lifecycle.scheduler.schedule(RouteCalculationScheduler::Request::Replan,
        [&] { ++factories; return first.future(); });
    lifecycle.scheduler.schedule(RouteCalculationScheduler::Request::Replan,
        [&] { ++factories; return second.future(); });
    lifecycle.scheduler.schedule(RouteCalculationScheduler::Request::Replan,
        [&] { ++factories; return second.future(); });
    scheduler.discardCurrent();
    QCOMPARE(factories, 1);
    first.addResult(RouteProvider::Route{});
    first.finish();
    QTRY_COMPARE_WITH_TIMEOUT(replacements, 1, 15000);
    QCOMPARE(factories, 2);
    QVERIFY(scheduler.busy());
    QCOMPARE(results, 0);
    second.addResult(RouteProvider::Route{});
    second.finish();
    QTRY_COMPARE_WITH_TIMEOUT(results, 1, 15000);
    QVERIFY(!scheduler.busy());
}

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
