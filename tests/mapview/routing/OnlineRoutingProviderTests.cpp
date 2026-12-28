#include <OsmAndCore/QtExtensions.h>

#include "MapViewTest.h"
#include "OnlineEngineTest.h"
#include "mapview/routing/progress/StopProgressTestAccess.h"
#include "mapview/TestSupport.h"
#include "mapview/CheckedTouch.h"
#include "map/MapView.h"
#include "routing/RouteProvider.h"
#include "routing/RoutePlanner.h"

#include <OsmAndCore/GpxDocument.h>

#include <QDateTime>
#include <QElapsedTimer>
#include <QHostAddress>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QQmlApplicationEngine>
#include <QPointer>
#include <QQuickItem>
#include <QQuickWindow>
#include <QSettings>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTcpServer>
#include <QTcpSocket>
#include <QUrlQuery>
#include <QtConcurrent>
#include <QtTest>

using namespace MapViewTestSupport;

void MapViewTest::routeRequestSynchronousReentry()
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
    planner.m_planning.targets.m_start = {1, 2};
    planner.m_planning.targets.m_end = {3, 4};
    planner.m_planning.targets.m_stops = {{5, 6}, {7, 8}};
    bool reentered = false;
    connect(&planner, &RoutePlanner::routeChanged, &planner, [&] {
        if (reentered)
            return;
        reentered = true;
        planner.m_planning.targets.m_start = {11, 12};
        planner.m_planning.targets.m_end = {13, 14};
        planner.m_planning.targets.m_stops = {{15, 16}, {17, 18}};
        StopProgressTestAccess::setPassed(planner.m_progressSession, 1);
        planner.calculate();
    });
    planner.calculate();
    QTRY_VERIFY(server.hasPendingConnections());
    auto *socket = server.nextPendingConnection();
    QTRY_VERIFY(socket->canReadLine());
    const auto request = socket->readLine().split(' ');
    QCOMPARE(request.size(), 3);
    QCOMPARE(QUrl::fromEncoded(request.at(1)).path(),
             QStringLiteral("/route/v1/car/11.000000,12.000000;15.000000,16.000000;17.000000,18.000000;13.000000,14.000000"));
    socket->write("HTTP/1.1 500 Error\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
    socket->flush();
    QTRY_VERIFY(!planner.m_calculationLifecycle.scheduler.busy());
    QVERIFY(!server.hasPendingConnections());
}

void MapViewTest::routeRequestReplacementAndClear()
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
    planner.m_planning.targets.m_start = {1, 2};
    planner.m_planning.targets.m_end = {3, 4};
    planner.m_planning.targets.m_stops = {{5, 6}};
    planner.calculate();
    QTRY_VERIFY(server.hasPendingConnections());
    auto *first = server.nextPendingConnection();
    QTRY_VERIFY(first->canReadLine());
    QCOMPARE(QUrl::fromEncoded(first->readLine().split(' ').at(1)).path(),
             QStringLiteral("/route/v1/car/1.000000,2.000000;5.000000,6.000000;3.000000,4.000000"));
    planner.m_planning.targets.m_start = {11, 12};
    planner.m_planning.targets.m_end = {13, 14};
    planner.calculate();
    planner.m_planning.targets.m_start = {21, 22};
    planner.m_planning.targets.m_end = {23, 24};
    planner.calculate();
    // Replacement has not started: subsequent live changes must be observed.
    planner.m_planning.targets.m_start = {31, 32};
    planner.m_planning.targets.m_end = {33, 34};
    planner.m_planning.targets.m_stops = {{35, 36}, {37, 38}};
    StopProgressTestAccess::setPassed(planner.m_progressSession, 1);
    first->write("HTTP/1.1 500 Error\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
    first->flush();
    QTRY_VERIFY(server.hasPendingConnections());
    auto *replacement = server.nextPendingConnection();
    QTRY_VERIFY(replacement->canReadLine());
    QCOMPARE(QUrl::fromEncoded(replacement->readLine().split(' ').at(1)).path(),
             QStringLiteral("/route/v1/car/31.000000,32.000000;35.000000,36.000000;37.000000,38.000000;33.000000,34.000000"));
    planner.calculate();
    planner.clear();
    replacement->write("HTTP/1.1 500 Error\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
    replacement->flush();
    QTRY_VERIFY(!planner.m_calculationLifecycle.scheduler.busy());
    QCOMPARE(planner.state(), RoutePlanner::Idle);
    QVERIFY(!server.hasPendingConnections());
}

static void verifyOsrmRequestLine(const QByteArray &requestLine, const QString &path)
{
    const auto parts = requestLine.trimmed().split(' ');
    QCOMPARE(parts.size(), 3);
    QCOMPARE(parts.at(0), QByteArray("GET"));
    QCOMPARE(parts.at(2), QByteArray("HTTP/1.1"));
    const auto target = QUrl::fromEncoded(parts.at(1));
    QCOMPARE(target.path(), path);
    QCOMPARE(QUrlQuery(target).allQueryItemValues(QStringLiteral("alternatives")),
             QStringList{QStringLiteral("true")});
}

static void replyWithOsrmAlternatives(QTcpSocket *connection)
{
    const QByteArray body = R"({"code":"Ok","routes":[{"distance":1000,"duration":100,"geometry":{"type":"LineString","coordinates":[[1,2],[3,4]]},"legs":[{"steps":[{"distance":20,"name":"Main","maneuver":{"type":"turn","modifier":"left","location":[1,2]}},{"distance":30,"name":"","maneuver":{"type":"roundabout","exit":2,"location":[3,4]}}]}]},{"distance":1200,"duration":120,"geometry":{"type":"LineString","coordinates":[[1,2],[2,3],[3,4]]},"legs":[]}]})";
    connection->write("HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nContent-Length: "
                          + QByteArray::number(body.size()) + "\r\nConnection: close\r\n\r\n" + body);
    connection->flush();
}

static void verifyOsrmProvider(RoutePlanner &planner, QTcpServer &server)
{
    auto options = planner.optionsForProfile(QStringLiteral("car"));
    options.onlineUrl = QStringLiteral("http://127.0.0.1:%1/route/v1/").arg(server.serverPort());
    auto future = QtConcurrent::run([options] {
        return RouteProvider::calculate({}, {1, 2}, {3, 4}, QStringLiteral("car"), {{2, 3}}, options);
    });
    QTRY_VERIFY(server.hasPendingConnections());
    auto *socket = server.nextPendingConnection();
    QTRY_VERIFY(socket->canReadLine());
    verifyOsrmRequestLine(socket->readLine(), QStringLiteral(
        "/route/v1/bike/1.000000,2.000000;2.000000,3.000000;3.000000,4.000000"));
    if (QTest::currentTestFailed())
        return;
    replyWithOsrmAlternatives(socket);
    QTRY_VERIFY(future.isFinished());
    auto route = future.result();
    QVERIFY2(route.error.isEmpty(), qPrintable(route.error));
    QCOMPARE(route.points.size(), 2);
    QCOMPARE(route.steps.size(), 2);
    QCOMPARE(route.steps.at(0).turn, QStringLiteral("TL"));
    QCOMPARE(route.steps.at(0).streetName, QStringLiteral("Main"));
    QCOMPARE(route.steps.at(1).turn, QStringLiteral("RNDB2"));
    QCOMPARE(route.alternatives.size(), 1);
    QCOMPARE(route.alternatives.first().distance, 1200.0);
    QCOMPARE(route.edgeTimes.size(), route.points.size() - 1);
    QCOMPARE(route.edgeTimes.first(), 100.0);
    QCOMPARE(route.stopIndices.size(), 1);
    QCOMPARE(route.alternatives.first().stopIndices, QList<qsizetype>{1});
    QCOMPARE(route.alternatives.first().edgeTimes.size(), 2);
    QVERIFY(qAbs(route.alternatives.first().edgeTimes.at(0)
                 + route.alternatives.first().edgeTimes.at(1) - 120.0) < 0.001);
    options.onlineUrl = QStringLiteral("file:///bad");
    route = RouteProvider::calculate({}, {1, 2}, {3, 4}, QStringLiteral("car"), {}, options);
    QVERIFY(!route.error.isEmpty());
}

void MapViewTest::onlineRoutingProvider()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("provider.ini")), QSettings::IniFormat);
    RoutePlanner planner;
    planner.setSettings(settings);
    planner.setRoutingProvider(QStringLiteral("osrm"));
    planner.setOnlineRoutingVehicle(QStringLiteral("bike"));
    planner.setOnlineRoutingUrl(QStringLiteral("http://127.0.0.1:1234/route/v1/"));
    RoutePlanner restored;
    restored.setSettings(settings);
    QCOMPARE(restored.routingProvider(), QStringLiteral("osrm"));
    QCOMPARE(restored.onlineRoutingVehicle(), QStringLiteral("bike"));
    QCOMPARE(restored.onlineRoutingUrl(), QStringLiteral("http://127.0.0.1:1234/route/v1/"));
    restored.setProfile(QStringLiteral("pedestrian"));
    QCOMPARE(restored.routingProvider(), QStringLiteral("offline"));

    QTcpServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    verifyOsrmProvider(planner, server);
    if (QTest::currentTestFailed())
        return;

    // Exercise selection through the real directions page, using only the local server.
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    if (window)
        window->showMaximized();
    QVERIFY(window && QTest::qWaitForWindowActive(window));
    QTRY_VERIFY(window->visibility() == QWindow::Maximized);
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    auto *uiPlanner = map->routePlanner();
    uiPlanner->setSettings(settings);
    uiPlanner->setOnlineRoutingUrl(QStringLiteral("http://127.0.0.1:%1/route/v1/").arg(server.serverPort()));
    uiPlanner->setRoutingProvider(QStringLiteral("osrm"));
    uiPlanner->begin();
    auto *touch = QTest::createTouchDevice();
    auto *optionsButton = sceneItem(window->contentItem(), QStringLiteral("routeOptions"));
    QTRY_VERIFY(optionsButton && optionsButton->isVisible());
    QVERIFY(CheckedTouch::tapControl(window, touch, optionsButton));
    continueToRouteOptions(window, touch);
    if (QTest::currentTestFailed())
        return;
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("routeOptionsPage")));
    waitForLayers(window);
    if (QTest::currentTestFailed())
        return;
    auto *add = sceneItem(window->contentItem(), QStringLiteral("addOnlineRoutingInstance"));
    QTRY_VERIFY(add && add->isVisible());
    QVERIFY(CheckedTouch::tapControl(window, touch, add));
    QTRY_VERIFY(!uiPlanner->onlineRoutingInstance().isEmpty());
    const auto instanceId = uiPlanner->onlineRoutingInstance();
    auto *name = sceneItem(window->contentItem(), QStringLiteral("onlineRoutingInstanceName"));
    QVERIFY(name && name->isVisible());
    saveScreenshot(window, QStringLiteral("phone-online-routing-configuration.png"));
    auto *back = window->findChild<QObject *>(QStringLiteral("closeRouteOptions"));
    QVERIFY(back && QMetaObject::invokeMethod(back, "trigger"));
    waitForLayers(window);
    if (QTest::currentTestFailed())
        return;
    uiPlanner->setOnlineRoutingInstance({});
    uiPlanner->choosePoint({1, 2});
    uiPlanner->choosePoint({3, 4});
    QTRY_VERIFY(server.hasPendingConnections());
    auto *socket = server.nextPendingConnection();
    QTRY_VERIFY(socket->canReadLine());
    verifyOsrmRequestLine(socket->readLine(), QStringLiteral(
        "/route/v1/bike/1.000000,2.000000;3.000000,4.000000"));
    if (QTest::currentTestFailed())
        return;
    replyWithOsrmAlternatives(socket);
    QTRY_COMPARE(uiPlanner->state(), RoutePlanner::Ready);
    QCOMPARE(uiPlanner->routeAlternatives().size(), 2);
    auto *directions = sceneItem(window->contentItem(), QStringLiteral("routeDirections"));
    QVERIFY(directions && directions->isVisible());
    QVERIFY(CheckedTouch::tapControl(window, touch, directions));
    const auto alternative = [window] {
        return sceneItem(window->contentItem(), QStringLiteral("routeAlternativeChoices"));
    };
    QTRY_VERIFY(alternative() && alternative()->isVisible());
    waitForLayers(window);
    if (QTest::currentTestFailed())
        return;
    QVERIFY(CheckedTouch::tapControl(window, touch, alternative()));
    QTRY_VERIFY(visibleComboBoxPopupChoice(alternative(), 1));
    auto *choice = visibleComboBoxPopupChoice(alternative(), 1);
    QVERIFY(choice);
    QVERIFY(CheckedTouch::tapControl(window, touch, choice));
    QTRY_COMPARE(uiPlanner->routeAlternativeIndex(), 1);
    const QList<QPointF> expectedPoints{{1, 2}, {2, 3}, {3, 4}};
    QCOMPARE(uiPlanner->points(), expectedPoints);
    saveScreenshot(window, QStringLiteral("phone-online-route-alternatives.png"));
    uiPlanner->startGuidance();
    uiPlanner->pauseGuidance();
    QVERIFY(uiPlanner->guidancePaused());
    const auto saved = settings.value(QStringLiteral("navigation/activeRoute"));
    const auto pausedPoints = uiPlanner->points();
    const auto pausedInstances = uiPlanner->onlineRoutingInstances();
    uiPlanner->setOnlineRoutingInstance(instanceId);
    uiPlanner->addOnlineRoutingInstance();
    QCOMPARE(uiPlanner->onlineRoutingInstance(), QString());
    QCOMPARE(uiPlanner->onlineRoutingInstances(), pausedInstances);
    uiPlanner->setRouteAlternativeIndex(0);
    QCOMPARE(uiPlanner->routeAlternativeIndex(), 1);
    QCOMPARE(uiPlanner->points(), pausedPoints);
    QVERIFY(!alternative()->isEnabled());
    const auto originalUrl = uiPlanner->onlineRoutingUrl();
    const auto originalVehicle = uiPlanner->onlineRoutingVehicle();
    const auto originalKey = uiPlanner->onlineRoutingApiKey();
    uiPlanner->setOnlineRoutingApiKey(QStringLiteral("changed-fixture"));
    uiPlanner->setOnlineRoutingUrl(QStringLiteral("http://127.0.0.1:9/route/"));
    uiPlanner->setOnlineRoutingVehicle(originalVehicle == QStringLiteral("car")
                                      ? QStringLiteral("bike") : QStringLiteral("car"));
    QCOMPARE(uiPlanner->onlineRoutingUrl(), originalUrl);
    QCOMPARE(uiPlanner->onlineRoutingVehicle(), originalVehicle);
    QCOMPARE(uiPlanner->onlineRoutingApiKey(), originalKey);
    QVERIFY(uiPlanner->guidancePaused());
    QCOMPARE(settings.value(QStringLiteral("navigation/activeRoute")), saved);
    RoutePlanner configured;
    settings.setValue(QStringLiteral("routing/onlineSelected/osrm/car"), instanceId);
    configured.setSettings(settings);
    QCOMPARE(configured.onlineRoutingInstance(), instanceId);
    const auto instanceName = configured.onlineRoutingInstanceName();
    configured.m_calculationLifecycle.finishInitialization(true);
    configured.setOnlineRoutingInstanceName(QStringLiteral("Changed"));
    configured.removeOnlineRoutingInstance();
    QCOMPARE(configured.onlineRoutingInstance(), instanceId);
    QCOMPARE(configured.onlineRoutingInstanceName(), instanceName);
    QCOMPARE(configured.onlineRoutingInstances(), pausedInstances);
    configured.m_calculationLifecycle.resetPresentation(true);
    configured.removeOnlineRoutingInstance();
    QVERIFY(configured.onlineRoutingInstance().isEmpty());
    QVERIFY(!configured.onlineRoutingInstances().contains(instanceId));
}

namespace {
static void sendRouteResponse(QTcpSocket *socket, const QByteArray &body)
{
    socket->write("HTTP/1.1 200 OK\r\nContent-Length: " + QByteArray::number(body.size())
                  + "\r\nConnection: close\r\n\r\n" + body);
    socket->flush();
}

static bool exchangeRouteRequest(QTcpServer &server, const QString &provider, const QByteArray &body,
                                 const QFuture<RouteProvider::Route> &future, QByteArray &request)
{
    QTcpSocket *socket = nullptr;
    bool complete = false;
    QElapsedTimer timer;
    timer.start();
    while (!complete && !future.isFinished() && timer.elapsed() < 10000) {
        if (!socket && server.hasPendingConnections())
            socket = server.nextPendingConnection();
        if (socket) {
            request += socket->readAll();
            const auto headerEnd = request.indexOf("\r\n\r\n");
            if (headerEnd >= 0) {
                qsizetype length = 0;
                bool hasLength = false;
                for (const auto &line : request.left(headerEnd).split('\n')) {
                    if (line.toLower().startsWith("content-length:")) {
                        bool valid = false;
                        length = line.mid(15).trimmed().toLongLong(&valid);
                        hasLength = valid && length >= 0;
                    }
                }
                complete = (provider != QLatin1String("ors") || hasLength)
                    && request.size() >= headerEnd + 4 + length;
            }
        }
        if (!complete)
            QTest::qWait(10);
    }
    if (socket && complete) {
        sendRouteResponse(socket, body);
    } else if (socket) {
        socket->abort();
    } else {
        server.close();
    }
    return complete;
}

void runOnlineEngine(QTcpServer &server, const QString &provider, const QByteArray &body,
                     const QByteArray &expected, bool success, bool credential = true,
                     const QString &expectedTurn = QStringLiteral("TL"),
                     const QString &expectedError = {})
{
    RouteProvider::Options options;
    options.onlineRouting = true;
    options.onlineProvider = provider;
    options.onlineVehicle = provider == QLatin1String("ors") ? QStringLiteral("foot-hiking") : QStringLiteral("bike");
    if (credential)
        options.onlineApiKey = provider == QLatin1String("graphhopper")
            ? QStringLiteral("fixture key&value") : QStringLiteral("fixture-key");
    options.onlineGpxTimestamps = true;
    options.onlineUrl = QStringLiteral("http://127.0.0.1:%1/route").arg(server.serverPort());
    if (provider == QLatin1String("graphhopper"))
        options.onlineUrl += QStringLiteral("?existing=retained");
    auto future = QtConcurrent::run([options] {
        return RouteProvider::calculate({}, {1, 2}, {3, 4}, QStringLiteral("car"), {{2, 3}}, options);
    });

    QByteArray request;
    const bool complete = exchangeRouteRequest(server, provider, body, future, request);
    future.waitForFinished();
    const auto route = future.result();
    QVERIFY2(complete, "Timed out receiving the complete HTTP request");
    QVERIFY2(request.contains(expected), request.constData());
    if (provider == QLatin1String("graphhopper")) {
        const auto target = request.left(request.indexOf("\r\n")).split(' ').value(1);
        const QUrlQuery query(QUrl::fromEncoded(target));
        QCOMPARE(query.allQueryItemValues(QStringLiteral("point")),
                 (QStringList{QStringLiteral("2.000000,1.000000"), QStringLiteral("3.000000,2.000000"),
                              QStringLiteral("4.000000,3.000000")}));
        QCOMPARE(query.queryItemValue(QStringLiteral("existing")), QStringLiteral("retained"));
        QCOMPARE(query.allQueryItemValues(QStringLiteral("points_encoded")), QStringList{QStringLiteral("false")});
        QCOMPARE(query.queryItemValue(QStringLiteral("key")), credential
                     ? QStringLiteral("fixture key&value") : QString());
    }
    if (provider == QLatin1String("ors")) {
        QCOMPARE(request.contains("Authorization: fixture-key"), credential);
        const auto json = QJsonDocument::fromJson(request.mid(request.indexOf("\r\n\r\n") + 4));
        QCOMPARE(json.object().value(QStringLiteral("coordinates")).toArray(),
                 (QJsonArray{QJsonArray{1, 2}, QJsonArray{2, 3}, QJsonArray{3, 4}}));
    }
    if (!success) {
        if (provider == QLatin1String("gpx"))
            QVERIFY(!route.error.isEmpty());
        else
            QCOMPARE(route.error, expectedError);
        return;
    }
    QVERIFY2(route.error.isEmpty(), qPrintable(route.error));
    QCOMPARE(route.points.size(), 3);
    if (provider == QLatin1String("gpx"))
        QCOMPARE(route.duration, 120.0);
    if (provider != QLatin1String("gpx")) {
        QCOMPARE(route.points, (QList<QPointF>{{1, 2}, {2, 3}, {3, 4}}));
        QCOMPARE(route.stopIndices, (QList<qsizetype>{1}));
        QCOMPARE(route.steps.size(), 1);
        QCOMPARE(route.steps.first().turn, expectedTurn);
        QCOMPARE(route.duration, 120.0);
    }
}

RouteProvider::Options graphHopperOptions(const QTcpServer &server)
{
    RouteProvider::Options options;
    options.onlineRouting = true;
    options.onlineProvider = QStringLiteral("graphhopper");
    options.onlineVehicle = QStringLiteral("bike");
    options.onlineUrl = QStringLiteral("http://127.0.0.1:%1/route").arg(server.serverPort());
    return options;
}
}

void MapViewTest::rejectsInvalidOnlineRoutingStopBeforeRequest()
{
    QTcpServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    const auto options = graphHopperOptions(server);
    QSignalSpy connections(&server, &QTcpServer::newConnection);
    QVERIFY(connections.isValid());
    auto future = QtConcurrent::run([options] {
        return RouteProvider::calculate({}, {1, 2}, {3, 4}, QStringLiteral("car"),
                                        {{2, 3}, {4, 91}}, options);
    });
    QTRY_VERIFY_WITH_TIMEOUT(future.isFinished() || server.hasPendingConnections(), 3000);
    if (server.hasPendingConnections())
        server.nextPendingConnection()->abort();
    QTRY_VERIFY_WITH_TIMEOUT(future.isFinished(), 3000);
    QCOMPARE(connections.count(), 0);
    const auto route = future.result();
    QCOMPARE(route.error, QCoreApplication::translate("RouteProvider", "Invalid route coordinate."));
    QVERIFY(route.points.isEmpty());
}

void MapViewTest::rejectsOnlineRoutingRedirectResponse()
{
    QTcpServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    const auto options = graphHopperOptions(server);
    auto future = QtConcurrent::run([options] {
        return RouteProvider::calculate({}, {1, 2}, {3, 4}, QStringLiteral("car"), {}, options);
    });
    QTRY_VERIFY_WITH_TIMEOUT(server.hasPendingConnections() || future.isFinished(), 3000);
    auto *socket = server.nextPendingConnection();
    QVERIFY(socket);
    QTRY_VERIFY_WITH_TIMEOUT(socket->canReadLine() || future.isFinished(), 3000);
    QVERIFY(socket->canReadLine());
    const auto requestLine = socket->readLine();
    QVERIFY(requestLine.startsWith("GET /route?"));
    socket->write("HTTP/1.1 302 Found\r\nLocation: /redirected\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
    socket->disconnectFromHost();
    QTRY_VERIFY_WITH_TIMEOUT(future.isFinished() || server.hasPendingConnections(), 3000);
    QVERIFY(!server.hasPendingConnections());
    const auto route = future.result();
    QCOMPARE(route.error, QCoreApplication::translate("RouteProvider", "Online routing failed (HTTP %1).").arg(302));
    QVERIFY(route.points.isEmpty());
}

void MapViewTest::onlineRoutingResponses_data()
{
    QTest::addColumn<QString>("provider");
    QTest::addColumn<QByteArray>("body");
    QTest::addColumn<QString>("turn");
    QTest::addColumn<QString>("error");
    QTest::addColumn<bool>("credential");

    const auto graphhopper = QStringLiteral("graphhopper");
    const auto ors = QStringLiteral("ors");
    const auto orsBody = [](const QByteArray &step) {
        return QByteArray(R"({"features":[{"geometry":{"type":"LineString","coordinates":[[1,2],[2,3],[3,4]]},"properties":{"summary":{"distance":1000,"duration":120},"segments":[{"steps":[)")
            + step + R"(]}]}}]})";
    };
    QTest::newRow("graphhopper-left") << graphhopper
        << QByteArray(R"({"paths":[{"distance":1000,"time":120000,"points":{"type":"LineString","coordinates":[[1,2],[2,3],[3,4]]},"instructions":[{"sign":-2,"text":"Turn left","street_name":"Main","distance":100,"interval":[1,2]}]}]})")
        << QStringLiteral("TL") << QString() << true;
    QTest::newRow("ors-left") << ors
        << orsBody(R"({"type":0,"instruction":"Turn left","name":"Main","distance":100,"way_points":[1,2]})")
        << QStringLiteral("TL") << QString() << true;
    QTest::newRow("ors-roundabout-exit") << ors
        << orsBody(R"({"type":7,"exit_number":3,"instruction":"Take third exit","distance":100,"way_points":[1,2]})")
        << QStringLiteral("RNDB3") << QString() << true;
    QTest::newRow("ors-roundabout") << ors
        << orsBody(R"({"type":7,"instruction":"Roundabout","distance":100,"way_points":[1,2]})")
        << QStringLiteral("RNDB") << QString() << true;
    QTest::newRow("graphhopper-bad-key") << graphhopper << QByteArray(R"({"message":"bad key"})")
        << QString() << QStringLiteral("bad key") << true;
    QTest::newRow("ors-invalid-json") << ors << QByteArray("not json") << QString()
        << QCoreApplication::translate("RouteProvider", "Invalid online routing response.") << true;
    QTest::newRow("ors-key-required") << ors << QByteArray(R"({"error":{"message":"API key required"}})")
        << QString() << QStringLiteral("API key required") << false;
}

void MapViewTest::onlineRoutingResponses()
{
    QFETCH(QString, provider);
    QFETCH(QByteArray, body);
    QFETCH(QString, turn);
    QFETCH(QString, error);
    QFETCH(bool, credential);

    QTcpServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    const QByteArray expected = provider == QLatin1String("ors")
        ? "POST /route/foot-hiking/geojson" : "profile=bike";
    runOnlineEngine(server, provider, body, expected, error.isEmpty(), credential, turn, error);
}

void OnlineEngineTest::providerChangeDuringNotification()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("reentry.ini")), QSettings::IniFormat);
    RoutePlanner planner;
    planner.setSettings(settings);
    planner.setRoutingProvider(QStringLiteral("graphhopper"));
    int notifications = 0;
    const auto connection = connect(&planner, &RoutePlanner::routingOptionsChanged, &planner, [&] {
        ++notifications;
        settings.setValue(QStringLiteral("routing/provider/car"), QStringLiteral("offline"));
        planner.m_state = RoutePlanner::Ready;
    });
    QSignalSpy routes(&planner, &RoutePlanner::routeChanged);
    planner.setOnlineRoutingUrl(QStringLiteral("https://example.test/route"));
    QCOMPARE(notifications, 1);
    QCOMPARE(routes.size(), 0);
    QCOMPARE(settings.value(QStringLiteral("routing/online/graphhopper/Url/car")).toString(),
             QStringLiteral("https://example.test/route"));

    settings.setValue(QStringLiteral("routing/provider/car"), QStringLiteral("graphhopper"));
    planner.m_state = RoutePlanner::Idle;
    planner.setOnlineRoutingVehicle(QStringLiteral("bike"));
    QCOMPARE(notifications, 2);
    QCOMPARE(routes.size(), 1);
    QCOMPARE(settings.value(QStringLiteral("routing/online/graphhopper/Vehicle/car")).toString(),
             QStringLiteral("bike"));
    disconnect(connection);
}

void OnlineEngineTest::nestedApiKeyNotification()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("nested.ini")), QSettings::IniFormat);
    RoutePlanner planner;
    planner.setSettings(settings);
    planner.setRoutingProvider(QStringLiteral("graphhopper"));
    QSignalSpy routes(&planner, &RoutePlanner::routeChanged);
    QStringList providers;
    connect(&planner, &RoutePlanner::routingOptionsChanged, &planner, [&] {
        providers.append(planner.routingProvider());
        if (providers.size() == 1) {
            QCOMPARE(planner.onlineRoutingApiKey(), QStringLiteral("sample"));
            planner.setOnlineRoutingApiKey(QStringLiteral("sample"));
            planner.setRoutingProvider(QStringLiteral("offline"));
            planner.m_state = RoutePlanner::Ready;
        }
    });
    planner.setRoutingProvider(QStringLiteral("graphhopper"));
    planner.setOnlineRoutingVehicle(QStringLiteral("invalid"));
    QVERIFY(providers.isEmpty());
    planner.setOnlineRoutingApiKey(QStringLiteral("sample"));
    QCOMPARE(providers, QStringList({"graphhopper", "offline"}));
    QCOMPARE(routes.size(), 0);
    QCOMPARE(planner.m_state, RoutePlanner::Ready);
}

void OnlineEngineTest::deletionDuringInstanceRename()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("rename.ini")), QSettings::IniFormat);
    QPointer<RoutePlanner> planner = new RoutePlanner(this);
    planner->setSettings(settings);
    planner->setRoutingProvider(QStringLiteral("graphhopper"));
    planner->addOnlineRoutingInstance();
    const auto id = planner->onlineRoutingInstance();
    QVERIFY(!id.isEmpty());
    connect(planner, &RoutePlanner::routingOptionsChanged, this, [&] { delete planner.data(); });
    planner->setOnlineRoutingInstanceName(QStringLiteral("Weekend"));
    QVERIFY(!planner);
    QCOMPARE(settings.value("routing/onlineInstances/" + id + "/Name").toString(), QStringLiteral("Weekend"));
}

void OnlineEngineTest::deletionBeforeOptionRecalculation()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("delete.ini")), QSettings::IniFormat);
    const auto exercise = [&](auto update) {
        settings.clear();
        QPointer<RoutePlanner> planner = new RoutePlanner(this);
        planner->setSettings(settings);
        planner->setRoutingProvider(QStringLiteral("graphhopper"));
        planner->m_state = RoutePlanner::Ready;
        connect(planner, &RoutePlanner::routingOptionsChanged, this, [&] { delete planner.data(); });
        update(*planner);
        return planner.isNull();
    };
    QVERIFY(exercise([](RoutePlanner &p) { p.setOnlineRoutingUrl("https://example.test/"); }));
    QVERIFY(exercise([](RoutePlanner &p) { p.setOnlineRoutingVehicle("bike"); }));
    QVERIFY(exercise([](RoutePlanner &p) { p.setOnlineRoutingApiKey("sample"); }));
    QVERIFY(exercise([](RoutePlanner &p) { p.setRoutingProvider("offline"); }));
    QVERIFY(exercise([](RoutePlanner &p) { p.setOnlineGpxFallback(!p.onlineGpxFallback()); }));
    QVERIFY(exercise([](RoutePlanner &p) { p.setOnlineGpxApproximationProfile("bike"); }));
    QVERIFY(exercise([](RoutePlanner &p) { p.addOnlineRoutingInstance(); }));
    QVERIFY(exercise([](RoutePlanner &p) { p.setConsiderTemporaryLimitations(!p.considerTemporaryLimitations()); }));
}

void OnlineEngineTest::removeSharedEngineAcrossProfiles()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings sharedSettings(directory.filePath(QStringLiteral("shared-engines.ini")), QSettings::IniFormat);
    RoutePlanner shared;
    shared.setSettings(sharedSettings);
    shared.setProfile(QStringLiteral("car"));
    shared.setRoutingProvider(QStringLiteral("graphhopper"));
    shared.setOnlineRoutingUrl(QStringLiteral("http://127.0.0.1:1111/car-default"));
    QCOMPARE(shared.onlineRoutingUrl(), QStringLiteral("http://127.0.0.1:1111/car-default"));
    shared.addOnlineRoutingInstance();
    const auto retainedInstance = shared.onlineRoutingInstance();
    QVERIFY(!retainedInstance.isEmpty());
    shared.setOnlineRoutingUrl(QStringLiteral("http://127.0.0.1:2222/retained"));
    shared.addOnlineRoutingInstance();
    const auto removedInstance = shared.onlineRoutingInstance();
    QVERIFY(!removedInstance.isEmpty());
    QVERIFY(removedInstance != retainedInstance);
    shared.setOnlineRoutingUrl(QStringLiteral("http://127.0.0.1:3333/shared"));
    shared.setProfile(QStringLiteral("bicycle"));
    shared.setRoutingProvider(QStringLiteral("graphhopper"));
    shared.setOnlineRoutingUrl(QStringLiteral("http://127.0.0.1:4444/bicycle-default"));
    QCOMPARE(shared.onlineRoutingUrl(), QStringLiteral("http://127.0.0.1:4444/bicycle-default"));
    shared.setOnlineRoutingInstance(removedInstance);
    QCOMPARE(shared.onlineRoutingInstance(), removedInstance);
    QCOMPARE(shared.onlineRoutingUrl(), QStringLiteral("http://127.0.0.1:3333/shared"));
    shared.setProfile(QStringLiteral("car"));
    QCOMPARE(shared.onlineRoutingInstance(), removedInstance);
    QCOMPARE(shared.onlineRoutingUrl(), QStringLiteral("http://127.0.0.1:3333/shared"));
    QCOMPARE(shared.onlineRoutingInstances(), (QStringList{retainedInstance, removedInstance}));

    shared.removeOnlineRoutingInstance();
    QCOMPARE(shared.onlineRoutingInstance(), QString());
    QCOMPARE(shared.onlineRoutingUrl(), QStringLiteral("http://127.0.0.1:1111/car-default"));
    QCOMPARE(shared.onlineRoutingInstances(), (QStringList{retainedInstance}));
    shared.setProfile(QStringLiteral("bicycle"));
    QCOMPARE(shared.onlineRoutingInstance(), QString());
    QCOMPARE(shared.onlineRoutingUrl(), QStringLiteral("http://127.0.0.1:4444/bicycle-default"));
    QCOMPARE(shared.onlineRoutingInstances(), (QStringList{retainedInstance}));
    shared.setOnlineRoutingInstance(retainedInstance);
    QCOMPARE(shared.onlineRoutingInstance(), retainedInstance);
    QCOMPARE(shared.onlineRoutingUrl(), QStringLiteral("http://127.0.0.1:2222/retained"));
}

static void configureOnlineProviders(RoutePlanner &planner)
{
    QCOMPARE(planner.routingProvider(), QStringLiteral("offline"));
    planner.setRoutingProvider(QStringLiteral("graphhopper"));
    planner.setOnlineRoutingUrl(QStringLiteral("http://127.0.0.1:1234/route"));
    planner.setOnlineRoutingVehicle(QStringLiteral("mtb"));
    planner.setOnlineRoutingApiKey(QStringLiteral("fixture-key"));
    planner.setRoutingProvider(QStringLiteral("ors"));
    planner.setOnlineRoutingVehicle(QStringLiteral("foot-hiking"));
    planner.setOnlineRoutingApiKey(QStringLiteral("ors-fixture"));
    planner.setRoutingProvider(QStringLiteral("graphhopper"));
    QCOMPARE(planner.onlineRoutingVehicle(), QStringLiteral("mtb"));
    QCOMPARE(planner.onlineRoutingApiKey(), QStringLiteral("fixture-key"));
}

static void configureGraphHopperInstances(RoutePlanner &restored, QString &firstInstance,
                                          QString &secondInstance)
{
    restored.addOnlineRoutingInstance();
    firstInstance = restored.onlineRoutingInstance();
    restored.setOnlineRoutingUrl(QStringLiteral("http://127.0.0.1:1111/first"));
    restored.setOnlineRoutingVehicle(QStringLiteral("foot"));
    restored.setOnlineRoutingInstanceName(QStringLiteral("Walking"));
    restored.addOnlineRoutingInstance();
    secondInstance = restored.onlineRoutingInstance();
    QVERIFY(firstInstance != secondInstance);
    restored.setOnlineRoutingUrl(QStringLiteral("http://127.0.0.1:2222/second"));
    restored.setOnlineRoutingVehicle(QStringLiteral("bike"));
    restored.setOnlineRoutingInstance(firstInstance);
    QCOMPARE(restored.onlineRoutingUrl(), QStringLiteral("http://127.0.0.1:1111/first"));
    QCOMPARE(restored.onlineRoutingVehicle(), QStringLiteral("foot"));
    restored.setOnlineRoutingInstance(secondInstance);
    QCOMPARE(restored.onlineRoutingVehicle(), QStringLiteral("bike"));
    QCOMPARE(restored.onlineRoutingUrl(), QStringLiteral("http://127.0.0.1:2222/second"));
    restored.setOnlineRoutingInstance({});
    QCOMPARE(restored.onlineRoutingUrl(), QStringLiteral("http://127.0.0.1:1234/route"));
}

void MapViewTest::onlineRoutingEngines()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("engines.ini")), QSettings::IniFormat);
    RoutePlanner planner;
    planner.setSettings(settings);
    configureOnlineProviders(planner);
    if (QTest::currentTestFailed())
        return;
    settings.sync();
    QSettings reopened(directory.filePath(QStringLiteral("engines.ini")), QSettings::IniFormat);
    RoutePlanner restored;
    restored.setSettings(reopened);
    QCOMPARE(restored.routingProvider(), QStringLiteral("graphhopper"));
    QCOMPARE(restored.onlineRoutingUrl(), QStringLiteral("http://127.0.0.1:1234/route"));
    restored.setRoutingProvider(QStringLiteral("ors"));
    QCOMPARE(restored.onlineRoutingVehicle(), QStringLiteral("foot-hiking"));
    QCOMPARE(restored.onlineRoutingApiKey(), QStringLiteral("ors-fixture"));
    restored.setProfile(QStringLiteral("bicycle"));
    QCOMPARE(restored.routingProvider(), QStringLiteral("offline"));
    restored.setProfile(QStringLiteral("car"));
    restored.setRoutingProvider(QStringLiteral("graphhopper"));
    QString firstInstance, secondInstance;
    configureGraphHopperInstances(restored, firstInstance, secondInstance);
    if (QTest::currentTestFailed())
        return;
    restored.setRoutingProvider(QStringLiteral("gpx"));
    restored.setOnlineGpxApproximate(true);
    restored.setOnlineGpxApproximationProfile(QStringLiteral("bicycle"));
    restored.setOnlineGpxTimestamps(true);
    restored.setOnlineGpxFallback(true);
    reopened.sync();
    QSettings thirdSettings(directory.filePath(QStringLiteral("engines.ini")), QSettings::IniFormat);
    RoutePlanner third;
    third.setSettings(thirdSettings);
    third.setRoutingProvider(QStringLiteral("graphhopper"));
    third.setOnlineRoutingInstance(firstInstance);
    QCOMPARE(third.onlineRoutingVehicle(), QStringLiteral("foot"));
    QCOMPARE(third.onlineRoutingInstanceName(), QStringLiteral("Walking"));
    third.setOnlineRoutingInstance(secondInstance);
    QCOMPARE(third.onlineRoutingUrl(), QStringLiteral("http://127.0.0.1:2222/second"));
    third.removeOnlineRoutingInstance();
    QCOMPARE(third.onlineRoutingInstance(), QString());
    QCOMPARE(third.onlineRoutingUrl(), QStringLiteral("http://127.0.0.1:1234/route"));
    third.setRoutingProvider(QStringLiteral("gpx"));
    QVERIFY(third.onlineGpxApproximate());
    QCOMPARE(third.onlineGpxApproximationProfile(), QStringLiteral("bicycle"));
    QVERIFY(third.onlineGpxTimestamps());
    QVERIFY(third.onlineGpxFallback());
    third.m_calculationLifecycle.finishInitialization(true);
    third.setOnlineGpxApproximate(false);
    third.setOnlineGpxTimestamps(false);
    third.setOnlineGpxFallback(false);
    third.setOnlineGpxApproximationProfile(QStringLiteral("car"));
    QVERIFY(third.onlineGpxApproximate());
    QVERIFY(third.onlineGpxTimestamps());
    QVERIFY(third.onlineGpxFallback());
    QCOMPARE(third.onlineGpxApproximationProfile(), QStringLiteral("bicycle"));
    third.m_calculationLifecycle.resetPresentation(true);
    third.setOnlineGpxApproximate(false);
    third.setOnlineGpxTimestamps(false);
    third.setOnlineGpxFallback(false);
    third.setOnlineGpxApproximationProfile(QStringLiteral("car"));
    QVERIFY(!third.onlineGpxApproximate());
    QVERIFY(!third.onlineGpxTimestamps());
    QVERIFY(!third.onlineGpxFallback());
    QCOMPARE(third.onlineGpxApproximationProfile(), QStringLiteral("car"));
}

void OnlineEngineTest::parsesDownloadedGpx()
{
    QTcpServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    runOnlineEngine(server, QStringLiteral("gpx"),
        R"(<?xml version="1.0"?><gpx version="1.1" creator="fixture" xmlns="http://www.topografix.com/GPX/1/1"><trk><trkseg><trkpt lat="2" lon="1"><time>2026-01-01T00:00:00Z</time></trkpt><trkpt lat="3" lon="2"><time>2026-01-01T00:01:00Z</time></trkpt><trkpt lat="4" lon="3"><time>2026-01-01T00:02:00Z</time></trkpt></trkseg></trk></gpx>)",
        "point=2.000000,1.000000", true);
    runOnlineEngine(server, QStringLiteral("gpx"), "<gpx>broken", "point=2.000000,1.000000", false);
}

static QByteArray timestampedTrace(const QList<QPointF> &trace, const QDateTime &timestamp)
{
    QByteArray gpx = R"(<gpx version="1.1" creator="fixture" xmlns="http://www.topografix.com/GPX/1/1"><trk><trkseg>)";
    for (qsizetype i = 0; i < trace.size(); ++i) {
        const auto &point = trace.at(i);
        gpx += "<trkpt lat=\"" + QByteArray::number(point.y(), 'f', 8)
            + "\" lon=\"" + QByteArray::number(point.x(), 'f', 8) + "\"><time>"
            + timestamp.addSecs(i * 30).toString(Qt::ISODate).toUtf8() + "</time></trkpt>";
    }
    gpx += "</trkseg></trk></gpx>";
    return gpx;
}

static void serveDownloadedTrace(QTcpServer &server, const QByteArray &gpx)
{
    QTRY_VERIFY(server.hasPendingConnections());
    auto *socket = server.nextPendingConnection();
    QTRY_VERIFY(socket->canReadLine());
    QVERIFY(socket->readLine().contains("point="));
    sendRouteResponse(socket, gpx);
}

static void verifySavedMatch(const RouteProvider::Route &matched, const QTemporaryDir &directory,
                             const QDateTime &timestamp, const QList<QPointF> &trace)
{
    const auto savedSegment = matched.gpx->tracks.first()->segments.first();
    QCOMPARE(savedSegment->points.first()->timestamp, timestamp);
    QCOMPARE(savedSegment->points.last()->timestamp, timestamp.addSecs((trace.size() - 1) * 30));
    QVERIFY(!savedSegment->routeSegments.isEmpty());
    const auto savedPath = directory.filePath(QStringLiteral("online-matched.gpx"));
    QVERIFY(matched.gpx->saveTo(savedPath, QStringLiteral("OsmAndRouterV2")));
    const auto reopenedDocument = OsmAnd::GpxDocument::loadFrom(savedPath);
    QVERIFY(reopenedDocument && !reopenedDocument->tracks.isEmpty());
    QCOMPARE(reopenedDocument->tracks.first()->segments.first()->points.last()->timestamp,
             timestamp.addSecs((trace.size() - 1) * 30));
    RouteProvider::TrackSelection savedSelection;
    savedSelection.document = reopenedDocument;
    RouteProvider::TrackApproach savedApproach;
    savedApproach.fromBeginning = true;
    savedApproach.routeConnections = false;
    const auto reopenedMatch = RouteProvider::followTrack(savedSelection, {}, QStringLiteral("car"), savedApproach);
    QVERIFY2(reopenedMatch.error.isEmpty(), qPrintable(reopenedMatch.error));
    QCOMPARE(reopenedMatch.steps.size(), matched.steps.size());
    QVERIFY(qAbs(reopenedMatch.duration - matched.duration) < 0.1);
}

void OnlineEngineTest::matchesFallbackTraceWithAndWithoutRoads()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    // A failed GPX service can fall back to the installed offline routing map.
    RouteProvider::Options fallback;
    fallback.onlineRouting = true;
    fallback.onlineProvider = QStringLiteral("gpx");
    fallback.onlineUrl = QStringLiteral("file:///invalid");
    fallback.onlineGpxFallback = true;
    const auto offline = RouteProvider::calculate(
        {QUrl::fromLocalFile(QStringLiteral(OSMLIN_TEST_MAP))},
        {24.159547, 56.92607}, {24.169659, 56.923128}, QStringLiteral("car"), {}, fallback);
    QVERIFY2(offline.error.isEmpty(), qPrintable(offline.error));
    QVERIFY(offline.points.size() > 2);

    QTcpServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    // The GPX provider can match a downloaded trace against the installed roads.
    const auto &trace = offline.points;
    const QList<QUrl> maps{QUrl::fromLocalFile(QStringLiteral(OSMLIN_TEST_MAP))};
    RouteProvider::Options approximation;
    approximation.onlineRouting = true;
    approximation.onlineProvider = QStringLiteral("gpx");
    approximation.onlineGpxApproximate = true;
    approximation.onlineGpxTimestamps = true;
    approximation.onlineGpxApproximationProfile = QStringLiteral("car");
    approximation.onlineUrl = QStringLiteral("http://127.0.0.1:%1/route").arg(server.serverPort());
    auto future = QtConcurrent::run([maps, trace, approximation] {
        return RouteProvider::calculate(maps, trace.constFirst(), trace.constLast(),
                                        QStringLiteral("car"), {}, approximation);
    });
    const auto timestamp = QDateTime::fromString(QStringLiteral("2026-01-01T00:00:00Z"), Qt::ISODate);
    const auto gpx = timestampedTrace(trace, timestamp);
    serveDownloadedTrace(server, gpx);
    if (QTest::currentTestFailed())
        return;
    QTRY_VERIFY(future.isFinished());
    const auto matched = future.result();
    QVERIFY2(matched.error.isEmpty(), qPrintable(matched.error));
    QCOMPARE(matched.approximationIndices.size(), trace.size());
    QVERIFY(matched.geometry);
    QVERIFY(matched.gpx && !matched.gpx->tracks.isEmpty());
    QVERIFY(!matched.steps.isEmpty());
    QCOMPARE(matched.edgeTimes.size(), matched.points.size() - 1);
    QVERIFY2(qAbs(matched.duration - (trace.size() - 1) * 30.0) < 0.01,
             qPrintable(QStringLiteral("duration %1 expected %2 original points %3 matched %4 mapped last %5")
                 .arg(matched.duration).arg((trace.size() - 1) * 30.0).arg(trace.size())
                 .arg(matched.points.size()).arg(matched.approximationIndices.last())));
    verifySavedMatch(matched, directory, timestamp, trace);
    if (QTest::currentTestFailed())
        return;
    // Missing offline roads retains the downloaded GPX and its timestamps.
    auto failureFuture = QtConcurrent::run([trace, approximation] {
        return RouteProvider::calculate({}, trace.first(), trace.last(), QStringLiteral("car"), {}, approximation);
    });
    serveDownloadedTrace(server, gpx);
    if (QTest::currentTestFailed())
        return;
    QTRY_VERIFY(failureFuture.isFinished());
    const auto unmatched = failureFuture.result();
    QVERIFY2(unmatched.error.isEmpty(), qPrintable(unmatched.error));
    QVERIFY(!unmatched.geometry);
    QCOMPARE(unmatched.points.size(), trace.size());
    QVERIFY(qAbs(unmatched.duration - (trace.size() - 1) * 30.0) < 0.01);
}

void OnlineEngineTest::reportsOfflineFallbackFailure()
{

    RouteProvider::Options noFallback;
    noFallback.onlineRouting = true;
    noFallback.onlineProvider = QStringLiteral("gpx");
    noFallback.onlineUrl = QStringLiteral("file:///invalid");
    const auto onlineError = RouteProvider::calculate({}, {1, 2}, {3, 4}, QStringLiteral("car"), {}, noFallback);
    QVERIFY(onlineError.error.contains(QStringLiteral("URL")));
    noFallback.onlineGpxFallback = true;
    const auto fallbackError = RouteProvider::calculate({}, {1, 2}, {3, 4}, QStringLiteral("car"), {}, noFallback);
    QVERIFY(!fallbackError.error.isEmpty());
    QVERIFY(fallbackError.error != onlineError.error);
}
