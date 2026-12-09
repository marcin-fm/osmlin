#include <OsmAndCore/QtExtensions.h>

#include "MapViewTest.h"
#include "mapview/TestSupport.h"
#include "map/MapView.h"
#include "settings/ApplicationProfiles.h"
#include "routing/RouteProvider.h"

#include <OsmAndCore/GpxDocument.h>

#include <QDir>
#include <QLocale>
#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QSettings>
#include <QTemporaryDir>
#include <QTcpServer>
#include <QTcpSocket>
#include <QtConcurrent>
#include <QtTest>

#include <algorithm>

using namespace MapViewTestSupport;

namespace {
QQuickItem *positionRoutingOption(QQuickWindow *window, const RoutePlanner *planner, const QString &id)
{
    auto *page = sceneItem(window->contentItem(), QStringLiteral("routeOptionsPage"));
    auto *list = page ? page->property("flickable").value<QQuickItem *>() : nullptr;
    if (!list)
        return nullptr;
    const auto options = planner->routingOptions();
    const auto match = std::find_if(options.begin(), options.end(), [&id](const QVariant &option) {
        return option.toMap().value(QStringLiteral("id")).toString() == id;
    });
    if (match == options.end())
        return nullptr;
    const auto index = static_cast<int>(std::distance(options.begin(), match));
    if (!QMetaObject::invokeMethod(list, "positionViewAtIndex", Q_ARG(int, index), Q_ARG(int, 2)))
        return nullptr;
    return list;
}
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
    auto options = planner.optionsForProfile(QStringLiteral("car"));
    options.onlineUrl = QStringLiteral("http://127.0.0.1:%1/route/v1/").arg(server.serverPort());
    auto future = QtConcurrent::run([options] {
        return RouteProvider::calculate({}, {1, 2}, {3, 4}, QStringLiteral("car"), {{2, 3}}, options);
    });
    QTRY_VERIFY(server.hasPendingConnections());
    auto *socket = server.nextPendingConnection();
    QTRY_VERIFY(socket->bytesAvailable() > 0);
    const auto request = socket->readAll();
    QVERIFY(request.contains("/route/v1/bike/1.000000,2.000000;2.000000,3.000000;3.000000,4.000000"));
    QVERIFY(request.contains("alternatives=true"));
    const QByteArray body = R"({"code":"Ok","routes":[{"distance":1000,"duration":100,"geometry":{"type":"LineString","coordinates":[[1,2],[3,4]]},"legs":[{"steps":[{"distance":20,"name":"Main","maneuver":{"type":"turn","modifier":"left","location":[1,2]}},{"distance":30,"name":"","maneuver":{"type":"roundabout","exit":2,"location":[3,4]}}]}]},{"distance":1200,"duration":120,"geometry":{"type":"LineString","coordinates":[[1,2],[2,3],[3,4]]},"legs":[]}]})";
    socket->write("HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nContent-Length: " + QByteArray::number(body.size()) + "\r\nConnection: close\r\n\r\n" + body);
    socket->flush();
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
    const auto tap = [window, touch](QQuickItem *item) {
        const auto point = sceneCenter(item);
        QTest::touchEvent(window, touch).press(0, point, window);
        QTest::touchEvent(window, touch).release(0, point, window);
    };
    auto *optionsButton = sceneItem(window->contentItem(), QStringLiteral("routeOptions"));
    QTRY_VERIFY(optionsButton && optionsButton->isVisible());
    tap(optionsButton);
    continueToRouteOptions(window, touch);
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("routeOptionsPage")));
    waitForLayers(window);
    auto *add = sceneItem(window->contentItem(), QStringLiteral("addOnlineRoutingInstance"));
    QTRY_VERIFY(add && add->isVisible());
    tap(add);
    QTRY_VERIFY(!uiPlanner->onlineRoutingInstance().isEmpty());
    const auto instanceId = uiPlanner->onlineRoutingInstance();
    auto *name = sceneItem(window->contentItem(), QStringLiteral("onlineRoutingInstanceName"));
    QVERIFY(name && name->isVisible());
    saveScreenshot(window, QStringLiteral("phone-online-routing-configuration.png"));
    auto *back = window->findChild<QObject *>(QStringLiteral("closeRouteOptions"));
    QVERIFY(back && QMetaObject::invokeMethod(back, "trigger"));
    waitForLayers(window);
    uiPlanner->setOnlineRoutingInstance({});
    uiPlanner->choosePoint({1, 2});
    uiPlanner->choosePoint({3, 4});
    QTRY_VERIFY(server.hasPendingConnections());
    socket = server.nextPendingConnection();
    QTRY_VERIFY(socket->bytesAvailable() > 0);
    socket->readAll();
    socket->write("HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nContent-Length: " + QByteArray::number(body.size()) + "\r\nConnection: close\r\n\r\n" + body);
    socket->flush();
    QTRY_COMPARE(uiPlanner->state(), RoutePlanner::Ready);
    QCOMPARE(uiPlanner->routeAlternatives().size(), 2);
    auto *directions = sceneItem(window->contentItem(), QStringLiteral("routeDirections"));
    QVERIFY(directions && directions->isVisible());
    tap(directions);
    const auto alternative = [window] {
        return sceneItem(window->contentItem(), QStringLiteral("routeAlternativeChoices"));
    };
    QTRY_VERIFY(alternative() && alternative()->isVisible());
    waitForLayers(window);
    tap(alternative());
    QTRY_VERIFY(alternative()->property("popup").value<QObject *>()->property("visible").toBool());
    auto *popup = alternative()->property("popup").value<QObject *>();
    auto *content = popup->property("contentItem").value<QQuickItem *>();
    QVERIFY(content);
    QQuickItem *choice = nullptr;
    const auto findChoice = [&](auto &&self, QQuickItem *item) -> void {
        if (item->property("index").isValid() && item->property("index").toInt() == 1
            && item->isVisible() && item->width() > 0 && item->height() > 0)
            choice = item;
        for (auto *child : item->childItems())
            self(self, child);
    };
    QTRY_VERIFY(([&] { findChoice(findChoice, content); return choice != nullptr; })());
    tap(choice);
    QTRY_COMPARE(uiPlanner->routeAlternativeIndex(), 1);
    QCOMPARE(uiPlanner->points().size(), 3);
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
    configured.m_guidancePaused = true;
    configured.setOnlineRoutingInstanceName(QStringLiteral("Changed"));
    configured.removeOnlineRoutingInstance();
    QCOMPARE(configured.onlineRoutingInstance(), instanceId);
    QCOMPARE(configured.onlineRoutingInstanceName(), instanceName);
    QCOMPARE(configured.onlineRoutingInstances(), pausedInstances);
    configured.m_guidancePaused = false;
    configured.removeOnlineRoutingInstance();
    QVERIFY(configured.onlineRoutingInstance().isEmpty());
    QVERIFY(!configured.onlineRoutingInstances().contains(instanceId));
}

void MapViewTest::onlineRoutingEngines()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("engines.ini")), QSettings::IniFormat);
    RoutePlanner planner;
    planner.setSettings(settings);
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
    restored.addOnlineRoutingInstance();
    const auto firstInstance = restored.onlineRoutingInstance();
    restored.setOnlineRoutingUrl(QStringLiteral("http://127.0.0.1:1111/first"));
    restored.setOnlineRoutingVehicle(QStringLiteral("foot"));
    restored.setOnlineRoutingInstanceName(QStringLiteral("Walking"));
    restored.addOnlineRoutingInstance();
    const auto secondInstance = restored.onlineRoutingInstance();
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
    third.m_guidancePaused = true;
    third.setOnlineGpxApproximate(false);
    third.setOnlineGpxTimestamps(false);
    third.setOnlineGpxFallback(false);
    third.setOnlineGpxApproximationProfile(QStringLiteral("car"));
    QVERIFY(third.onlineGpxApproximate());
    QVERIFY(third.onlineGpxTimestamps());
    QVERIFY(third.onlineGpxFallback());
    QCOMPARE(third.onlineGpxApproximationProfile(), QStringLiteral("bicycle"));
    third.m_guidancePaused = false;
    third.setOnlineGpxApproximate(false);
    third.setOnlineGpxTimestamps(false);
    third.setOnlineGpxFallback(false);
    third.setOnlineGpxApproximationProfile(QStringLiteral("car"));
    QVERIFY(!third.onlineGpxApproximate());
    QVERIFY(!third.onlineGpxTimestamps());
    QVERIFY(!third.onlineGpxFallback());
    QCOMPARE(third.onlineGpxApproximationProfile(), QStringLiteral("car"));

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
    const auto run = [&](const QString &provider, const QByteArray &body, const QByteArray &expected,
                         bool success, bool credential = true, const QString &expectedTurn = QStringLiteral("TL")) {
        RouteProvider::Options options;
        options.onlineRouting = true;
        options.onlineProvider = provider;
        options.onlineVehicle = provider == QLatin1String("ors") ? QStringLiteral("foot-hiking") : QStringLiteral("bike");
        if (credential)
            options.onlineApiKey = QStringLiteral("fixture-key");
        options.onlineGpxTimestamps = true;
        options.onlineUrl = QStringLiteral("http://127.0.0.1:%1/route").arg(server.serverPort());
        auto future = QtConcurrent::run([options] {
            return RouteProvider::calculate({}, {1, 2}, {3, 4}, QStringLiteral("car"), {{2, 3}}, options);
        });
        QTRY_VERIFY(server.hasPendingConnections());
        auto *socket = server.nextPendingConnection();
        QTRY_VERIFY(socket->bytesAvailable() > 0);
        QByteArray request = socket->readAll();
        if (provider == QLatin1String("ors")) {
            QTRY_VERIFY(request.contains("\r\n\r\n"));
            const auto bodyStart = request.indexOf("\r\n\r\n") + 4;
            QTRY_VERIFY_WITH_TIMEOUT(request.size() > bodyStart || (request += socket->readAll()).size() > bodyStart, 5000);
        }
        QVERIFY2(request.contains(expected), request.constData());
        if (provider == QLatin1String("ors")) {
            QCOMPARE(request.contains("Authorization: fixture-key"), credential);
            QVERIFY(request.contains("[1,2]"));
        }
        socket->write("HTTP/1.1 200 OK\r\nContent-Length: " + QByteArray::number(body.size()) + "\r\nConnection: close\r\n\r\n" + body);
        socket->flush();
        QTRY_VERIFY(future.isFinished());
        const auto route = future.result();
        if (!success) {
            QVERIFY(!route.error.isEmpty());
            return;
        }
        QVERIFY2(route.error.isEmpty(), qPrintable(route.error));
        QCOMPARE(route.points.size(), 3);
        if (provider == QLatin1String("gpx"))
            QCOMPARE(route.duration, 120.0);
        if (provider != QLatin1String("gpx")) {
            QCOMPARE(route.stopIndices.size(), 1);
            QCOMPARE(route.steps.size(), 1);
            QCOMPARE(route.steps.first().turn, expectedTurn);
            QCOMPARE(route.duration, 120.0);
        }
    };
    run(QStringLiteral("graphhopper"),
        R"({"paths":[{"distance":1000,"time":120000,"points":{"type":"LineString","coordinates":[[1,2],[2,3],[3,4]]},"instructions":[{"sign":-2,"text":"Turn left","street_name":"Main","distance":100,"interval":[1,2]}]}]})",
        "profile=bike", true);
    run(QStringLiteral("ors"),
        R"({"features":[{"geometry":{"type":"LineString","coordinates":[[1,2],[2,3],[3,4]]},"properties":{"summary":{"distance":1000,"duration":120},"segments":[{"steps":[{"type":0,"instruction":"Turn left","name":"Main","distance":100,"way_points":[1,2]}]}]}}]})",
        "POST /route/foot-hiking/geojson", true);
    run(QStringLiteral("ors"),
        R"({"features":[{"geometry":{"type":"LineString","coordinates":[[1,2],[2,3],[3,4]]},"properties":{"summary":{"distance":1000,"duration":120},"segments":[{"steps":[{"type":7,"exit_number":3,"instruction":"Take third exit","distance":100,"way_points":[1,2]}]}]}}]})",
        "POST /route/foot-hiking/geojson", true, true, QStringLiteral("RNDB3"));
    run(QStringLiteral("ors"),
        R"({"features":[{"geometry":{"type":"LineString","coordinates":[[1,2],[2,3],[3,4]]},"properties":{"summary":{"distance":1000,"duration":120},"segments":[{"steps":[{"type":7,"instruction":"Roundabout","distance":100,"way_points":[1,2]}]}]}}]})",
        "POST /route/foot-hiking/geojson", true, true, QStringLiteral("RNDB"));
    run(QStringLiteral("gpx"),
        R"(<?xml version="1.0"?><gpx version="1.1" creator="fixture" xmlns="http://www.topografix.com/GPX/1/1"><trk><trkseg><trkpt lat="2" lon="1"><time>2026-01-01T00:00:00Z</time></trkpt><trkpt lat="3" lon="2"><time>2026-01-01T00:01:00Z</time></trkpt><trkpt lat="4" lon="3"><time>2026-01-01T00:02:00Z</time></trkpt></trkseg></trk></gpx>)",
        "point=2.000000,1.000000", true);
    run(QStringLiteral("graphhopper"), R"({"message":"bad key"})", "profile=bike", false);
    run(QStringLiteral("ors"), "not json", "POST /route/foot-hiking/geojson", false);
    run(QStringLiteral("ors"), R"({"error":{"message":"API key required"}})",
        "POST /route/foot-hiking/geojson", false, false);
    run(QStringLiteral("gpx"), "<gpx>broken", "point=2.000000,1.000000", false);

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
    QTRY_VERIFY(server.hasPendingConnections());
    auto *socket = server.nextPendingConnection();
    QTRY_VERIFY(socket->canReadLine());
    QVERIFY(socket->readLine().contains("point="));
    QByteArray gpx = R"(<gpx version="1.1" creator="fixture" xmlns="http://www.topografix.com/GPX/1/1"><trk><trkseg>)";
    const auto timestamp = QDateTime::fromString(QStringLiteral("2026-01-01T00:00:00Z"), Qt::ISODate);
    for (qsizetype i = 0; i < trace.size(); ++i) {
        const auto &point = trace.at(i);
        gpx += "<trkpt lat=\"" + QByteArray::number(point.y(), 'f', 8)
            + "\" lon=\"" + QByteArray::number(point.x(), 'f', 8) + "\"><time>"
            + timestamp.addSecs(i * 30).toString(Qt::ISODate).toUtf8() + "</time></trkpt>";
    }
    gpx += "</trkseg></trk></gpx>";
    socket->write("HTTP/1.1 200 OK\r\nContent-Length: " + QByteArray::number(gpx.size())
                  + "\r\nConnection: close\r\n\r\n" + gpx);
    socket->flush();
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

    // Missing offline roads retains the downloaded GPX and its timestamps.
    auto failureFuture = QtConcurrent::run([trace, approximation] {
        return RouteProvider::calculate({}, trace.first(), trace.last(), QStringLiteral("car"), {}, approximation);
    });
    QTRY_VERIFY(server.hasPendingConnections());
    socket = server.nextPendingConnection();
    QTRY_VERIFY(socket->canReadLine());
    socket->readAll();
    socket->write("HTTP/1.1 200 OK\r\nContent-Length: " + QByteArray::number(gpx.size())
                  + "\r\nConnection: close\r\n\r\n" + gpx);
    socket->flush();
    QTRY_VERIFY(failureFuture.isFinished());
    const auto unmatched = failureFuture.result();
    QVERIFY2(unmatched.error.isEmpty(), qPrintable(unmatched.error));
    QVERIFY(!unmatched.geometry);
    QCOMPARE(unmatched.points.size(), trace.size());
    QVERIFY(qAbs(unmatched.duration - (trace.size() - 1) * 30.0) < 0.01);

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

void MapViewTest::editsNumericRoutingChoicesWithTouch()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("routing.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    QVERIFY(profiles.setAvailable(RouteProvider::transitProfile, true));
    profiles.setActive(RouteProvider::transitProfile);
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                 {QStringLiteral("profiles"), QVariant::fromValue(&profiles)}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window && QTest::qWaitForWindowActive(window));
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    map->restoreMaps({testMap()}, {24.16, 56.93}, 14);
    QTRY_VERIFY(map->mapAvailable());
    auto *planner = map->routePlanner();
    planner->setSettings(settings);
    planner->setProfile(RouteProvider::transitProfile);
    planner->begin();

    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    auto *touch = QTest::createTouchDevice();
    const auto tap = [window, touch](const QQuickItem *control) {
        const auto position = sceneCenter(control);
        QTest::touchEvent(window, touch).press(0, position, window);
        QTest::touchEvent(window, touch).release(0, position, window);
    };
    QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject *>(QStringLiteral("profilesAction")), "trigger"));
    waitForLayers(window);
    QTRY_VERIFY(item("profileTransitRoutingOptions") && item("profileTransitRoutingOptions")->isVisible());
    tap(item("profileTransitRoutingOptions"));
    waitForLayers(window);
    QTRY_VERIFY(item("routingChoice-max_num_changes"));
    auto *combo = item("routingChoice-max_num_changes");
    QCOMPARE(combo->property("currentText").toString(), QStringLiteral("2"));
    auto *popup = combo->property("popup").value<QObject *>();
    QVERIFY(popup);
    tap(combo);
    QTRY_VERIFY(popup->property("visible").toBool());
    auto *choices = popup->property("contentItem").value<QQuickItem *>();
    QVERIFY(choices);
    const auto first = [&] { return sceneItem(choices, QStringLiteral("routingChoiceValue-0.0")); };
    QTRY_VERIFY(first() && first()->isVisible());
    tap(first());
    const auto key = QStringLiteral("routing/numericChoices/public_transport/max_num_changes");
    QTRY_COMPARE(settings.value(key).toString(), QStringLiteral("0.0"));
    QTRY_VERIFY(item("routingChoice-max_num_changes"));
    QCOMPARE(item("routingChoice-max_num_changes")->property("currentText").toString(), QStringLiteral("0"));
    saveScreenshot(window, QStringLiteral("phone-transit-routing-options.png"));

    const auto selection = [](const RoutePlanner &routing, const QString &id) {
        for (const auto &entry : routing.routingOptions()) {
            const auto row = entry.toMap();
            if (row.value(QStringLiteral("id")) != id)
                continue;
            const auto choices = row.value(QStringLiteral("choices")).toList();
            const auto index = row.value(QStringLiteral("current")).toInt();
            return choices.value(index).toMap().value(QStringLiteral("id")).toString();
        }
        return QString();
    };
    RoutePlanner restored;
    restored.setSettings(settings);
    const auto transfers = QStringLiteral("max_num_changes");
    restored.setProfile(RouteProvider::transitProfile);
    QCOMPARE(selection(restored, transfers), QStringLiteral("0.0"));
    restored.setRoutingChoice(transfers, QStringLiteral("4.0"));
    QCOMPARE(selection(restored, transfers), QStringLiteral("0.0"));
    restored.setProfile(QStringLiteral("truck"));
    const auto axleLoad = QStringLiteral("maxaxleload");
    QCOMPARE(selection(restored, axleLoad), QStringLiteral("0.0"));
    QVERIFY(selection(restored, transfers).isEmpty());
    restored.setRoutingChoice(axleLoad, QStringLiteral("7.5"));
    QCOMPARE(selection(restored, axleLoad), QStringLiteral("7.5"));
    settings.setValue(key, QStringLiteral("invalid"));
    restored.setSettings(settings);
    restored.setProfile(RouteProvider::transitProfile);
    QCOMPARE(selection(restored, transfers), QStringLiteral("2.0"));
    restored.setRoutingChoice(transfers, QStringLiteral("2.0"));
    QVERIFY(!settings.contains(key));
}

void MapViewTest::changesRoutingProfileWithTouch()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("profiles.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    QVERIFY(profiles.setAvailable(QStringLiteral("truck"), true));
    QVERIFY(profiles.setAvailable(QStringLiteral("motorcycle"), true));
    profiles.setActive(QStringLiteral("truck"));
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                 {QStringLiteral("profiles"), QVariant::fromValue(&profiles)}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window && QTest::qWaitForWindowActive(window));
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    const auto fixture = QUrl::fromLocalFile(QStringLiteral(OSMLIN_TEST_MAP));
    map->restoreMaps({fixture}, {24.159547, 56.92607}, 16);
    QTRY_VERIFY(map->mapAvailable());
    auto *planner = map->routePlanner();
    QTRY_COMPARE(planner->profile(), QStringLiteral("truck"));
    const auto customCar = profiles.createProfile(QStringLiteral("car"), QStringLiteral("Custom car"));
    QVERIFY(!customCar.isEmpty());
    const auto customCar2 = profiles.createProfile(QStringLiteral("car"), QStringLiteral("Another car"));
    QVERIFY(!customCar2.isEmpty());
    QVERIFY(customCar != customCar2);
    planner->setSettings(settings);
    profiles.setActive(QStringLiteral("default"));
    planner->setSelectedApplicationProfile(customCar);
    QCOMPARE(planner->selectedApplicationProfile(), customCar);
    QCOMPARE(planner->profile(), QStringLiteral("car"));
    planner->setSelectedApplicationProfile(customCar2);
    QCOMPARE(planner->selectedApplicationProfile(), customCar2);
    QCOMPARE(profiles.active(), QStringLiteral("default"));
    planner->setSelectedApplicationProfile(QStringLiteral("invalid-profile"));
    QCOMPARE(planner->selectedApplicationProfile(), customCar2);
    RoutePlanner restored;
    restored.setSettings(settings);
    restored.setApplicationProfiles(&profiles);
    QCOMPARE(restored.selectedApplicationProfile(), customCar2);
    QCOMPARE(restored.profile(), QStringLiteral("car"));
    restored.setProfile(QStringLiteral("truck"));
    QCOMPARE(restored.selectedApplicationProfile(), QStringLiteral("truck"));
    QCOMPARE(settings.value(QStringLiteral("routing/selectedApplicationProfile")).toString(), QStringLiteral("truck"));
    restored.setSelectedApplicationProfile(customCar2);
    restored.setProfile(QStringLiteral("car"));
    QCOMPARE(restored.selectedApplicationProfile(), customCar2);
    QSignalSpy selectionChanges(&restored, &RoutePlanner::selectedApplicationProfileChanged);
    QVERIFY(profiles.setAvailable(customCar, false));
    QCOMPARE(restored.selectedApplicationProfile(), customCar2);
    QCOMPARE(selectionChanges.size(), 0);
    QVERIFY(profiles.setAvailable(customCar, true));
    QCOMPARE(selectionChanges.size(), 0);
    profiles.setActive(QStringLiteral("truck"));
    QVERIFY(profiles.setAvailable(customCar2, false));
    QCOMPARE(restored.selectedApplicationProfile(), QStringLiteral("truck"));
    QCOMPARE(restored.profile(), QStringLiteral("truck"));
    QCOMPARE(selectionChanges.size(), 1);
    QCOMPARE(settings.value(QStringLiteral("routing/selectedApplicationProfile")).toString(), QStringLiteral("truck"));
    QVERIFY(profiles.setAvailable(customCar2, true));
    settings.remove(QStringLiteral("routing/selectedApplicationProfile"));
    RoutePlanner noSaved;
    noSaved.setSettings(settings);
    noSaved.setApplicationProfiles(&profiles);
    QCOMPARE(noSaved.selectedApplicationProfile(), QStringLiteral("truck"));
    profiles.setActive(QStringLiteral("default"));
    settings.remove(QStringLiteral("routing/selectedApplicationProfile"));
    RoutePlanner browseFallback;
    browseFallback.setSettings(settings);
    browseFallback.setApplicationProfiles(&profiles);
    QVERIFY(!browseFallback.selectedApplicationProfile().isEmpty());
    QCOMPARE(browseFallback.selectedApplicationProfile(),
             browseFallback.applicationRoutingProfiles().first().toMap().value(QStringLiteral("id")).toString());
    {
        RoutePlanner trackPlanner;
        trackPlanner.setSettings(settings);
        trackPlanner.setApplicationProfiles(&profiles);
        trackPlanner.setSelectedApplicationProfile(QStringLiteral("public_transport"));
        // Use the actual transit router regardless of the application profile ID.
        trackPlanner.setProfile(RouteProvider::transitProfile);
        QCOMPARE(trackPlanner.profile(), RouteProvider::transitProfile);
        auto document = std::make_shared<OsmAnd::GpxDocument>();
        auto track = std::make_shared<OsmAnd::GpxDocument::Track>();
        auto segment = std::make_shared<OsmAnd::GpxDocument::TrkSegment>();
        for (double longitude : {0.0, 0.01}) {
            auto point = std::make_shared<OsmAnd::GpxDocument::WptPt>();
            point->position = {0, longitude};
            segment->points.append(point);
        }
        track->segments.append(segment);
        document->tracks.append(track);
        QVERIFY(trackPlanner.followTrack({document}, {}));
        QCOMPARE(trackPlanner.profile(), QStringLiteral("pedestrian"));
        QCOMPARE(trackPlanner.selectedApplicationProfile(), QStringLiteral("pedestrian"));
        trackPlanner.setProfile(RouteProvider::transitProfile);
        QCOMPARE(trackPlanner.profile(), QStringLiteral("pedestrian"));
        QCOMPARE(trackPlanner.selectedApplicationProfile(), QStringLiteral("pedestrian"));
    }
    profiles.setActive(QStringLiteral("truck"));
    auto routingRows = planner->applicationRoutingProfiles();
    const auto findRoute = [](const QVariantList &rows, const QString &id) {
        for (const auto &value : rows) {
            const auto row = value.toMap();
            if (row.value(QStringLiteral("id")).toString() == id)
                return row;
        }
        return QVariantMap{};
    };
    QCOMPARE(findRoute(routingRows, customCar).value(QStringLiteral("routingProfile")).toString(), QStringLiteral("car"));
    QCOMPARE(findRoute(routingRows, customCar2).value(QStringLiteral("routingProfile")).toString(), QStringLiteral("car"));
    QVERIFY(profiles.setAvailable(customCar, false));
    routingRows = planner->applicationRoutingProfiles();
    QVERIFY(findRoute(routingRows, customCar).isEmpty());
    QVERIFY(!findRoute(routingRows, customCar2).isEmpty());
    QVERIFY(findRoute(routingRows, QStringLiteral("default")).isEmpty());
    planner->begin();

    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    auto *touch = QTest::createTouchDevice();
    const auto touchAt = [window, touch](const QPoint &point) {
        QTest::touchEvent(window, touch).press(0, point, window);
        QTest::touchEvent(window, touch).release(0, point, window);
    };
    QTRY_VERIFY(item("routeOptions") && item("routeOptions")->isVisible());
    QVERIFY(!window->grabWindow().isNull());
    touchAt(sceneCenter(item("routeOptions")));
    continueToRouteOptions(window, touch);
    QTRY_VERIFY(item("routeOptionsPage"));
    waitForLayers(window);
    auto *optionsList = positionRoutingOption(window, planner, QStringLiteral("allow_private_for_truck"));
    QVERIFY(optionsList);
    QTRY_VERIFY(item("routingSwitch-allow_private_for_truck")
                && optionsList->contains(optionsList->mapFromScene(sceneCenter(item("routingSwitch-allow_private_for_truck")))));
    saveScreenshot(window, QStringLiteral("phone-truck-routing.png"));

    // Return to the map and switch to a different derived profile from the phone's selector.
    auto *stack = window->property("pageStack").value<QObject *>();
    QVERIFY(stack);
    auto *layers = stack->property("layers").value<QObject *>();
    QVERIFY(layers);
    waitForLayers(window);
    auto *back = window->findChild<QObject *>(QStringLiteral("closeRouteOptions"));
    QVERIFY(back);
    QVERIFY(QMetaObject::invokeMethod(back, "trigger"));
    QTRY_COMPARE(layers->property("depth").toInt(), 1);
    waitForLayers(window);
    QTRY_VERIFY(item("routeProfile") && item("routeProfile")->isVisible());
    QVERIFY(!window->grabWindow().isNull());
    auto *selector = item("routeProfile");
    auto *popup = selector->property("popup").value<QObject *>();
    QVERIFY(popup);
    touchAt(sceneCenter(selector));
    QTRY_VERIFY(popup->property("visible").toBool());
    QVERIFY2(popup->property("width").toReal() >= 180,
             "Routing profile popup is too narrow for profile names");
    saveScreenshot(window, QStringLiteral("phone-route-profile-popup.png"));
    auto *choices = popup->property("contentItem").value<QQuickItem *>();
    QVERIFY(choices);
    auto *truckChoice = sceneItem(choices, QStringLiteral("routeProfile-truck"));
    QVERIFY(truckChoice);
    QVERIFY(truckChoice->property("highlighted").toBool());
    const auto motorcycle = [choices] {
        return sceneItem(choices, QStringLiteral("routeProfile-motorcycle"));
    };
    QTRY_VERIFY(motorcycle() && motorcycle()->isVisible());
    QVERIFY(!motorcycle()->property("highlighted").toBool());
    QVERIFY(!window->grabWindow().isNull());
    touchAt(sceneCenter(motorcycle()));
    QTRY_COMPARE(planner->profile(), QStringLiteral("motorcycle"));
    QVERIFY(planner->fastProfile());
    touchAt(sceneCenter(selector));
    QTRY_VERIFY(popup->property("visible").toBool());
    QTRY_VERIFY(motorcycle() && motorcycle()->property("highlighted").toBool());
    saveScreenshot(window, QStringLiteral("phone-route-profile-selected.png"));
}

void MapViewTest::appliesRoutingOptions_data()
{
    QTest::addColumn<QString>("mapName");
    QTest::addColumn<QPointF>("start");
    QTest::addColumn<QPointF>("end");
    QTest::addColumn<QString>("optionId");
    QTest::addColumn<QStringList>("included");
    QTest::addColumn<QStringList>("excluded");

    // OsmAnd's test_routing.json, cases 84 and 87.
    QTest::newRow("avoid toll roads") << QStringLiteral("Routing_test_84.obf")
        << QPointF(9.060545, 45.546784) << QPointF(9.072073, 45.524871) << QStringLiteral("avoid_toll")
        << QStringList{QStringLiteral("168717230"), QStringLiteral("168717229")}
        << QStringList{QStringLiteral("172431715"), QStringLiteral("422836062")};
    QTest::newRow("fuel-efficient way") << QStringLiteral("Routing_test_87_car_short_way_with_srtm.obf")
        << QPointF(6.328254, 45.628017) << QPointF(6.272303, 45.757845) << QStringLiteral("short_way")
        << QStringList{QStringLiteral("661016568")} << QStringList{QStringLiteral("180298830")};
}

void MapViewTest::appliesRoutingOptions()
{
    QFETCH(QString, mapName);
    QFETCH(QPointF, start);
    QFETCH(QPointF, end);
    QFETCH(QString, optionId);
    QFETCH(QStringList, included);
    QFETCH(QStringList, excluded);
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("routing.ini")), QSettings::IniFormat);
    const auto fixture = QUrl::fromLocalFile(QDir(QStringLiteral(OSMLIN_ROUTING_FIXTURES)).filePath(mapName));
    RouteProvider::Options options;
    options.switches.insert(optionId, true);
    const auto route = RouteProvider::calculate({fixture}, start, end, QStringLiteral("car"), {}, options);
    QVERIFY2(route.error.isEmpty(), qPrintable(route.error));
    QVERIFY(route.gpx);
    QStringList roads;
    for (const auto &track : route.gpx->tracks) {
        for (const auto &segment : track->segments) {
            for (const auto &extension : segment->extensions) {
                if (extension->name != QLatin1String("route"))
                    continue;
                for (const auto &entry : extension->subextensions)
                    roads.append(entry->attributes.value(QStringLiteral("id")));
            }
        }
    }
    for (const auto &road : included)
        QVERIFY2(roads.contains(road), qPrintable(road));
    for (const auto &road : excluded)
        QVERIFY2(!roads.contains(road), qPrintable(road));

    // Case 84 checks correctness with avoidance enabled; this extract already avoids those roads by default.
    if (optionId != QLatin1String("short_way"))
        return;

    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window);
    QVERIFY(QTest::qWaitForWindowExposed(window));
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    map->restoreMaps({fixture}, start, 14);
    QTRY_COMPARE(map->openedMaps(), QList<QUrl>{fixture});
    auto *planner = map->routePlanner();
    planner->setSettings(settings);
    planner->begin();
    planner->choosePoint(start);
    planner->choosePoint(end);
    QTRY_COMPARE_WITH_TIMEOUT(planner->state(), RoutePlanner::Ready, 15000);
    const auto original = planner->points();

    auto *touch = QTest::createTouchDevice();
    const auto tap = [window, touch](QQuickItem *item) {
        const auto point = sceneCenter(item);
        QTest::touchEvent(window, touch).press(0, point, window);
        QTest::touchEvent(window, touch).release(0, point, window);
    };
    auto *optionsButton = sceneItem(window->contentItem(), QStringLiteral("routeOptions"));
    QVERIFY(optionsButton);
    tap(optionsButton);
    continueToRouteOptions(window, touch);
    const auto item = [window, optionId] {
        return sceneItem(window->contentItem(), QStringLiteral("routingSwitch-") + optionId);
    };
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("routeOptionsPage")));
    waitForLayers(window);
    auto *optionsList = positionRoutingOption(window, planner, optionId);
    QVERIFY(optionsList);
    QTRY_VERIFY(item() && optionsList->contains(optionsList->mapFromScene(sceneCenter(item()))));
    QVERIFY(!item()->property("checked").toBool());
    tap(item());
    QCOMPARE(planner->state(), RoutePlanner::Calculating);
    QTRY_COMPARE_WITH_TIMEOUT(planner->state(), RoutePlanner::Ready, 15000);
    QCOMPARE(planner->points(), route.points);
    QTRY_VERIFY(item() && item()->property("checked").toBool());
    saveScreenshot(window, QStringLiteral("phone-route-options.png"));

    RoutePlanner restored;
    restored.setSettings(settings);
    const auto option = [&restored](const QString &id) {
        for (const auto &entry : restored.routingOptions()) {
            const auto data = entry.toMap();
            if (data.value(QStringLiteral("id")) == id)
                return data.value(QStringLiteral("enabled"));
        }
        return QVariant();
    };
    QCOMPARE(option(optionId), QVariant(true));
    restored.setProfile(QStringLiteral("bicycle"));
    QCOMPARE(option(optionId), QVariant(false));
    const auto toll = QStringLiteral("avoid_toll");
    QVERIFY(!option(toll).isValid());
    restored.setRoutingSwitch(toll, false);
    QVERIFY(!settings.contains(QStringLiteral("routing/switches/bicycle/avoid_toll")));
    restored.setProfile(QStringLiteral("pedestrian"));
    const auto elevation = QStringLiteral("height_obstacles");
    QCOMPARE(option(elevation), QVariant(true));
    restored.setRoutingSwitch(elevation, false);
    QCOMPARE(option(elevation), QVariant(false));
    QCOMPARE(settings.value(QStringLiteral("routing/switches/pedestrian/height_obstacles")), QVariant(false));
    restored.setRoutingSwitch(elevation, true);
    QVERIFY(!settings.contains(QStringLiteral("routing/switches/pedestrian/height_obstacles")));
    restored.setProfile(QStringLiteral("car"));
    QCOMPARE(option(optionId), QVariant(true));

    optionsList = positionRoutingOption(window, planner, optionId);
    QVERIFY(optionsList);
    QTRY_VERIFY(item() && optionsList->contains(optionsList->mapFromScene(sceneCenter(item()))));
    QVERIFY(item()->property("checked").toBool());
    tap(item());
    QCOMPARE(planner->state(), RoutePlanner::Calculating);
    QTRY_COMPARE_WITH_TIMEOUT(planner->state(), RoutePlanner::Ready, 15000);
    QCOMPARE(planner->points(), original);
    QVERIFY(!settings.contains(QStringLiteral("routing/switches/car/short_way")));
    planner->startGuidance();
    planner->pauseGuidance();
    QVERIFY(planner->guidancePaused());
    const auto saved = settings.value(QStringLiteral("navigation/activeRoute"));
    QCOMPARE(planner->routingProvider(), QStringLiteral("offline"));
    planner->setRoutingProvider(QStringLiteral("osrm"));
    const auto originalMethod = planner->calculationMethod();
    const auto originalLimitations = planner->considerTemporaryLimitations();
    planner->setCalculationMethod(originalMethod == RoutePlanner::StandardOnly
                                  ? RoutePlanner::Automatic : RoutePlanner::StandardOnly);
    planner->setConsiderTemporaryLimitations(!originalLimitations);
    planner->setRoutingSwitch(optionId, true);
    planner->setRoutingChoice(QStringLiteral("driving_style"), QStringLiteral("driving_style_balance"));
    planner->setRoutingDimension(QStringLiteral("width"), 2.5);
    QVERIFY(planner->guidancePaused());
    QCOMPARE(planner->routingProvider(), QStringLiteral("offline"));
    QCOMPARE(planner->calculationMethod(), originalMethod);
    QCOMPARE(planner->considerTemporaryLimitations(), originalLimitations);
    QCOMPARE(settings.value(QStringLiteral("navigation/activeRoute")), saved);
    QVERIFY(!settings.contains(QStringLiteral("routing/switches/car/short_way")));
    QVERIFY(!item()->isEnabled());
    auto *providerControl = sceneItem(window->contentItem(), QStringLiteral("routingProvider"));
    QVERIFY(providerControl);
    QVERIFY(!providerControl->isEnabled());
    planner->stopGuidance();
    QTRY_VERIFY(item()->isEnabled());
    QTRY_VERIFY(providerControl->isEnabled());
}

void MapViewTest::appliesVehicleWidth_data()
{
    QTest::addColumn<double>("width");
    QTest::addColumn<QString>("included");
    QTest::addColumn<QString>("excluded");

    // OsmAnd's test_routing.json, cases 85 and 86.
    QTest::newRow("1.4 metres") << 1.4 << QStringLiteral("603901209") << QStringLiteral("1414134253");
    QTest::newRow("1.5 metres") << 1.5 << QStringLiteral("1414134253") << QStringLiteral("603901209");
}

void MapViewTest::appliesVehicleWidth()
{
    QFETCH(double, width);
    QFETCH(QString, included);
    QFETCH(QString, excluded);
    const auto map = QUrl::fromLocalFile(QDir(QStringLiteral(OSMLIN_ROUTING_FIXTURES))
        .filePath(QStringLiteral("Routing_test_85_86_bike_width.obf")));
    RouteProvider::Options options;
    options.dimensions.insert(QStringLiteral("width"), width);
    const auto route = RouteProvider::calculate({map}, {13.351945, 52.514825}, {13.354453, 52.516738},
                                                 QStringLiteral("bicycle"), {}, options);
    QVERIFY2(route.error.isEmpty(), qPrintable(route.error));
    QVERIFY(route.gpx && !route.gpx->tracks.isEmpty());
    QStringList roads;
    for (const auto &segment : route.gpx->tracks.constFirst()->segments)
        for (const auto &extension : segment->extensions)
            if (extension->name == QLatin1String("route"))
                for (const auto &entry : extension->subextensions)
                    roads.append(entry->attributes.value(QStringLiteral("id")));
    QVERIFY2(roads.contains(included), qPrintable(roads.join(QLatin1Char(' '))));
    QVERIFY(!roads.contains(excluded));
}

void MapViewTest::editsBicycleRoutingPreferencesWithTouch()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("routing.ini")), QSettings::IniFormat);
    const auto fixture = QUrl::fromLocalFile(QDir(QStringLiteral(OSMLIN_ROUTING_FIXTURES))
        .filePath(QStringLiteral("Routing_test_85_86_bike_width.obf")));
    const QPointF start(13.351945, 52.514825);
    const QPointF end(13.354453, 52.516738);
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window);
    QVERIFY(QTest::qWaitForWindowExposed(window));
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    map->restoreMaps({fixture}, start, 14);
    QTRY_COMPARE(map->openedMaps(), QList<QUrl>{fixture});
    auto *planner = map->routePlanner();
    planner->setSettings(settings);
    planner->setProfile(QStringLiteral("bicycle"));
    planner->begin();
    planner->choosePoint(start);
    planner->choosePoint(end);
    QTRY_COMPARE_WITH_TIMEOUT(planner->state(), RoutePlanner::Ready, 15000);
    const auto original = planner->points();
    auto *touch = QTest::createTouchDevice();
    const auto tap = [window, touch](QQuickItem *item) {
        const auto point = sceneCenter(item);
        QTest::touchEvent(window, touch).press(0, point, window);
        QTest::touchEvent(window, touch).release(0, point, window);
    };
    auto *optionsButton = sceneItem(window->contentItem(), QStringLiteral("routeOptions"));
    QVERIFY(optionsButton);
    tap(optionsButton);
    continueToRouteOptions(window, touch);
    const auto choice = [window] {
        return sceneItem(window->contentItem(), QStringLiteral("routingChoice-driving_style"));
    };
    QTRY_VERIFY(choice() && choice()->isVisible());
    waitForLayers(window);
    const QString ridingStyle = QStringLiteral("routing/groups/bicycle/driving_style");
    QVERIFY(!settings.contains(ridingStyle));
    planner->setRoutingChoice(QStringLiteral("driving_style"), QStringLiteral("relief_smoothness_factor_hills"));
    QVERIFY(!settings.contains(ridingStyle));
    revealControl(choice());
    tap(choice());
    QTRY_VERIFY(choice()->property("popup").value<QObject *>()->property("visible").toBool());
    QTest::keyClick(window, Qt::Key_End);
    QTest::keyClick(window, Qt::Key_Return);
    QTRY_COMPARE(settings.value(ridingStyle).toString(), QStringLiteral("driving_style_speed"));
    QTRY_COMPARE_WITH_TIMEOUT(planner->state(), RoutePlanner::Ready, 15000);
    planner->setRoutingChoice(QStringLiteral("driving_style"), QStringLiteral("driving_style_balance"));
    QVERIFY(!settings.contains(ridingStyle));
    QTRY_COMPARE_WITH_TIMEOUT(planner->state(), RoutePlanner::Ready, 15000);

    const auto dimension = [window] {
        return sceneItem(window->contentItem(), QStringLiteral("routingDimension-width"));
    };
    auto *optionsList = positionRoutingOption(window, planner, QStringLiteral("width"));
    QVERIFY(optionsList);
    waitForLayers(window);
    QTRY_VERIFY(dimension() && dimension()->isVisible() && optionsList->contains(
        dimension()->mapToItem(optionsList, dimension()->boundingRect().center())));
    tap(dimension());
    const auto input = [window] { return sceneItem(window->contentItem(), QStringLiteral("routingDimensionInput")); };
    QTRY_VERIFY(input() && input()->hasActiveFocus());
    const QString value = QLocale().toString(1.5, 'f', 1);
    for (const auto digit : value)
        QTest::keyClick(window, digit.toLatin1());
    saveScreenshot(window, QStringLiteral("phone-bicycle-width.png"));
    QTest::keyClick(window, Qt::Key_Return);
    QTRY_COMPARE_WITH_TIMEOUT(planner->state(), RoutePlanner::Ready, 15000);
    QVERIFY(planner->points() != original);
    const auto width = QStringLiteral("routing/dimensions/bicycle/width");
    QCOMPARE(settings.value(width).toDouble(), 1.5);
    planner->setRoutingDimension(QStringLiteral("width"), -1);
    QCOMPARE(settings.value(width).toDouble(), 1.5);

    RoutePlanner restored;
    restored.setSettings(settings);
    restored.setProfile(QStringLiteral("car"));
    restored.setRoutingDimension(QStringLiteral("width"), 2.5);
    QCOMPARE(settings.value(QStringLiteral("routing/dimensions/car/width")).toDouble(), 2.5);
    restored.setProfile(QStringLiteral("bicycle"));
    restored.setRoutingDimension(QStringLiteral("width"), 0);
    QVERIFY(!settings.contains(width));
}

void MapViewTest::managesAvoidedRoadWithTouch()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto settingsPath = directory.filePath(QStringLiteral("routing.ini"));
    QSettings settings(settingsPath, QSettings::IniFormat);
    const auto fixture = QUrl::fromLocalFile(QStringLiteral(OSMLIN_TEST_MAP));
    const QPointF start(24.159547, 56.92607);
    const QPointF end(24.169659, 56.923128);
    const auto car = QStringLiteral("car");
    const auto baseline = RouteProvider::calculate({fixture}, start, end, car);
    QVERIFY2(baseline.error.isEmpty(), qPrintable(baseline.error));
    // The fixture's OSM way 43992440 retains its low bits in the routing index.
    constexpr qint64 roadId = 2815516217;
    const auto matchesRoad = [](const auto &span) { return span.road.id == roadId; };
    const auto span = std::find_if(baseline.roads.cbegin(), baseline.roads.cend(), matchesRoad);
    QVERIFY(span != baseline.roads.cend());
    const auto middle = (baseline.points.at(span->first) + baseline.points.at(span->first + 1)) / 2;
    const auto picked = RouteProvider::roadOnRoute(baseline, middle, 5);
    QVERIFY(picked);
    QCOMPARE(picked->id, roadId);
    QVERIFY(!RouteProvider::roadOnRoute(baseline, QPointF(), 100));

    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window);
    QVERIFY(QTest::qWaitForWindowActive(window));
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    map->restoreMaps({fixture}, middle, 18);
    QTRY_COMPARE(map->openedMaps(), QList<QUrl>{fixture});
    QTRY_VERIFY(QLineF(map->center(), middle).length() < 0.00001);
    auto *planner = map->routePlanner();
    planner->setSettings(settings);
    planner->begin();
    planner->choosePoint(start);
    planner->choosePoint(end);
    QTRY_COMPARE_WITH_TIMEOUT(planner->state(), RoutePlanner::Ready, 15000);
    QCOMPARE(planner->points(), baseline.points);

    auto *touch = QTest::createTouchDevice();
    const auto tap = [window, touch](QQuickItem *item) {
        const auto point = sceneCenter(item);
        QTest::touchEvent(window, touch).press(0, point, window);
        QTest::touchEvent(window, touch).release(0, point, window);
    };
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    const auto point = sceneCenter(map);
    QTest::touchEvent(window, touch).press(0, point, window);
    QTRY_VERIFY(item("placePanel") && item("placePanel")->isVisible());
    QTest::touchEvent(window, touch).release(0, point, window);
    openPlaceActions(window, touch);
    QVERIFY(item("avoidRoadAtPlace") && item("avoidRoadAtPlace")->isVisible());
    QVERIFY(!window->grabWindow().isNull());
    tap(item("avoidRoadAtPlace"));
    QTRY_COMPARE(planner->avoidedRoads().size(), 1);
    settings.sync();
    const auto stored = settings.value(QStringLiteral("routing/avoidedRoads/car")).toList();
    QCOMPARE(stored.size(), 1);
    QCOMPARE(stored.first().toMap().value(QStringLiteral("id")).toLongLong(), roadId);
    QTRY_COMPARE_WITH_TIMEOUT(planner->state(), RoutePlanner::Ready, 15000);
    RouteProvider::Options options;
    options.avoidedRoads.append(*picked);
    const auto detour = RouteProvider::calculate({fixture}, start, end, car, {}, options);
    QVERIFY2(detour.error.isEmpty(), qPrintable(detour.error));
    QVERIFY(std::none_of(detour.roads.cbegin(), detour.roads.cend(), matchesRoad));
    QVERIFY(detour.points != baseline.points);
    QCOMPARE(planner->points(), detour.points);

    QSettings reopened(settingsPath, QSettings::IniFormat);
    RoutePlanner restored;
    restored.setSettings(reopened);
    QCOMPARE(restored.avoidedRoads(), planner->avoidedRoads());
    restored.setProfile(QStringLiteral("bicycle"));
    QVERIFY(restored.avoidedRoads().isEmpty());
    restored.setProfile(car);
    QCOMPARE(restored.avoidedRoads().size(), 1);

    QVERIFY(item("routeOptions") && item("routeOptions")->isVisible());
    tap(item("routeOptions"));
    continueToRouteOptions(window, touch);
    QTRY_VERIFY(item("avoidedRoadsOption") && item("avoidedRoadsOption")->isVisible());
    waitForLayers(window);
    tap(item("avoidedRoadsOption"));
    QTRY_VERIFY(item("removeAvoidedRoad0") && item("removeAvoidedRoad0")->isVisible());
    waitForLayers(window);
    saveScreenshot(window, QStringLiteral("phone-avoided-roads.png"));
    planner->startGuidance();
    QVERIFY(planner->guiding());
    planner->pauseGuidance();
    QVERIFY(planner->guidancePaused());
    const auto savedRoute = settings.value(QStringLiteral("navigation/activeRoute"));
    const auto savedRoads = planner->avoidedRoads();
    QVERIFY(!planner->canAvoidRoad());
    QVERIFY(!item("removeAvoidedRoad0")->isEnabled());
    planner->avoidRoad(middle, 5);
    planner->removeAvoidedRoad(0);
    QCOMPARE(planner->avoidedRoads(), savedRoads);
    QCOMPARE(settings.value(QStringLiteral("routing/avoidedRoads/car")).toList(), stored);
    QCOMPARE(settings.value(QStringLiteral("navigation/activeRoute")), savedRoute);
    QCOMPARE(planner->points(), detour.points);
    QVERIFY(planner->guidancePaused());
    planner->stopGuidance();
    QTRY_VERIFY(item("removeAvoidedRoad0")->isEnabled());
    tap(item("removeAvoidedRoad0"));
    QTRY_VERIFY(planner->avoidedRoads().isEmpty());
    QTRY_COMPARE_WITH_TIMEOUT(planner->state(), RoutePlanner::Ready, 15000);
    QCOMPARE(planner->points(), baseline.points);
}

void MapViewTest::findsNearbyRoadAndRejectsUncoveredPoint()
{
    RoutePlanner planner;
    planner.setMaps({QUrl::fromLocalFile(QStringLiteral(OSMLIN_TEST_MAP))});
    QSignalSpy failure(&planner, &RoutePlanner::roadAvoidanceFailed);
    planner.avoidRoad(QPointF(), 32);
    QTRY_COMPARE(failure.size(), 1);
    QVERIFY(planner.avoidedRoads().isEmpty());
    planner.avoidRoad({24.159547, 56.92607}, 32);
    QTRY_COMPARE(planner.avoidedRoads().size(), 1);
    planner.avoidRoad({24.159547, 56.92607}, 32);
    QTRY_COMPARE(failure.size(), 2);
    QCOMPARE(planner.avoidedRoads().size(), 1);
}
