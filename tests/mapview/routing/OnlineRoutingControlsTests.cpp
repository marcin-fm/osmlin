#include "MapViewTest.h"
#include "mapview/TestSupport.h"
#include "map/MapView.h"

#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QSettings>
#include <QTemporaryDir>
#include <QtTest>

using namespace MapViewTestSupport;

static void tapRoutingOption(QQuickWindow *window, QPointingDevice *touch, QQuickItem *control)
{
    QVERIFY(control && control->isVisible() && control->isEnabled());
    revealControl(control);
    const auto point = sceneCenter(control);
    QVERIFY(QRect(QPoint(), window->size()).contains(point));
    QTest::touchEvent(window, touch).press(0, point, window);
    QTest::touchEvent(window, touch).release(0, point, window);
}

static void selectProvider(QQuickWindow *window, QPointingDevice *touch, QQuickItem *provider,
                           QObject *popup, bool gpx)
{
    tapRoutingOption(window, touch, provider);
    if (QTest::currentTestFailed()) return;
    QTRY_VERIFY(popup->property("visible").toBool());
    QTest::keyClick(window, gpx ? Qt::Key_End : Qt::Key_Home);
    if (!gpx) {
        QTest::keyClick(window, Qt::Key_Down);
        QTest::keyClick(window, Qt::Key_Down);
    }
    QTest::keyClick(window, Qt::Key_Return);
    QTRY_VERIFY(!popup->property("visible").toBool());
}

void MapViewTest::opensVoiceSettingsAtRequestedSection()
{
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window && QTest::qWaitForWindowActive(window));
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    map->restoreMaps({testMap()}, QPointF(0, 0), 13);
    QTRY_COMPARE(map->openedMaps(), QList<QUrl>{testMap()});
    window->setProperty("firstRun", false);
    map->routePlanner()->begin();
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    auto *touch = QTest::createTouchDevice();
    QTRY_VERIFY(item("routeOptions") && item("routeOptions")->isVisible());
    QVERIFY(item("routeOptions")->isEnabled());
    saveScreenshot(window, QStringLiteral("voice-shortcut-before-options.png"));
    tapRoutingOption(window, touch, item("routeOptions"));
    QTRY_VERIFY(item("routeSheetVoiceSettings") && item("routeSheetVoiceSettings")->isVisible());
    window->resize(580, 272);
    QTRY_COMPARE(window->height(), 272);
    continueToRouteOptions(window, touch, QStringLiteral("routeSheetVoiceSettings"));
    if (QTest::currentTestFailed()) return;
    QTRY_VERIFY(item("routeOptionsPage") && item("voiceProvider"));
    auto *page = item("routeOptionsPage");
    auto *list = page->property("flickable").value<QQuickItem *>();
    QVERIFY(list);
    QTRY_VERIFY(page->property("initialSection").toString().isEmpty());
    auto *voice = item("voiceProvider");
    QTRY_VERIFY(list->contains(list->mapFromScene(sceneCenter(voice))));
}

void MapViewTest::editsOnlineRoutingControlsWithFocus()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("routing.ini")), QSettings::IniFormat);
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window && QTest::qWaitForWindowActive(window));
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    auto *planner = map->routePlanner();
    planner->setSettings(settings);
    planner->setProfile(QStringLiteral("car"));
    planner->begin();
    QCOMPARE(planner->state(), RoutePlanner::PickStart);
    QCOMPARE(planner->routingProvider(), QStringLiteral("offline"));
    QVERIFY(!planner->hasDestination());
    QSignalSpy stateChanges(planner, &RoutePlanner::stateChanged);
    const auto points = planner->points();
    const auto activeRoute = settings.value(QStringLiteral("navigation/activeRoute"));

    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    auto *touch = QTest::createTouchDevice();
    const auto openOptions = [&] {
        QTRY_VERIFY(item("routeOptions") && item("routeOptions")->isVisible());
        tapRoutingOption(window, touch, item("routeOptions"));
        if (QTest::currentTestFailed()) return;
        continueToRouteOptions(window, touch);
    };
    openOptions();
    if (QTest::currentTestFailed()) return;

    auto *provider = item("routingProvider");
    auto *url = item("onlineRoutingUrl");
    auto *vehicle = item("onlineRoutingVehicle");
    auto *key = item("onlineRoutingApiKey");
    auto *approximate = item("onlineGpxApproximate");
    auto *timestamps = item("onlineGpxTimestamps");
    auto *fallback = item("onlineGpxFallback");
    auto *approximationProfile = item("onlineGpxApproximationProfile");
    QVERIFY(provider && url && vehicle && key && approximate && timestamps && fallback && approximationProfile);
    auto *voice = item("voiceProvider");
    auto *distance = item("routeRecalculationDistance");
    auto *simulation = item("navigationSimulationMode");
    QVERIFY(voice && distance && simulation);
    QCOMPARE(provider->property("displayText").toString(), QStringLiteral("Offline"));
    QCOMPARE(voice->property("displayText").toString(), QStringLiteral("Automatic"));
    QCOMPARE(distance->property("displayText").toString(), QStringLiteral("Recalculation distance: Default"));
    map->setSimulateNavigation(true);
    QTRY_VERIFY(simulation->isVisible());
    QCOMPARE(simulation->property("displayText").toString(), QStringLiteral("Fast preview"));
    QVERIFY(!url->isVisible());
    auto *popup = provider->property("popup").value<QObject *>();
    QVERIFY(popup);
    selectProvider(window, touch, provider, popup, false);
    if (QTest::currentTestFailed()) return;
    QTRY_COMPARE(planner->routingProvider(), QStringLiteral("graphhopper"));
    QTRY_VERIFY(url->isVisible() && vehicle->isVisible() && key->isVisible());
    QCOMPARE(provider->property("displayText").toString(), QStringLiteral("GraphHopper online"));
    QCOMPARE(vehicle->property("displayText").toString(), QStringLiteral("Car"));
    QVERIFY(!approximate->isVisible());
    const auto defaultUrl = QStringLiteral("https://graphhopper.com/api/1/route");
    QCOMPARE(planner->onlineRoutingUrl(), defaultUrl);
    QCOMPARE(url->property("text").toString(), defaultUrl);
    // Newly visible rows still have their implicit size until ColumnLayout runs.
    QTRY_COMPARE(url->width(), provider->width());
    QTRY_VERIFY(url->y() > provider->y());
    tapRoutingOption(window, touch, url);
    if (QTest::currentTestFailed()) return;
    QTRY_VERIFY(url->hasActiveFocus());
    QTest::keyClick(window, Qt::Key_A, Qt::ControlModifier);
    const QByteArray edited("http://127.0.0.1:1234/route");
    for (const char ch : edited)
        QTest::keyClick(window, ch);
    QCOMPARE(url->property("text").toString(), QString::fromLatin1(edited));
    QCOMPARE(planner->onlineRoutingUrl(), defaultUrl);
    QVERIFY(!settings.contains(QStringLiteral("routing/online/graphhopper/Url/car")));
    tapRoutingOption(window, touch, vehicle);
    if (QTest::currentTestFailed()) return;
    QTRY_VERIFY(!url->hasActiveFocus());
    QTRY_COMPARE(planner->onlineRoutingUrl(), QString::fromLatin1(edited));
    QCOMPARE(settings.value(QStringLiteral("routing/online/graphhopper/Url/car")).toString(),
             QString::fromLatin1(edited));
    auto *vehiclePopup = vehicle->property("popup").value<QObject *>();
    QVERIFY(vehiclePopup);
    QTRY_VERIFY(vehiclePopup->property("visible").toBool());
    QTest::keyClick(window, Qt::Key_End);
    QTest::keyClick(window, Qt::Key_Return);
    QTRY_VERIFY(!vehiclePopup->property("visible").toBool());
    QTRY_COMPARE(planner->onlineRoutingVehicle(), QStringLiteral("small_truck"));
    QCOMPARE(vehicle->property("displayText").toString(), QStringLiteral("Small truck"));

    selectProvider(window, touch, provider, popup, true);
    if (QTest::currentTestFailed()) return;
    QTRY_COMPARE(planner->routingProvider(), QStringLiteral("gpx"));
    QTRY_VERIFY(url->isVisible() && approximate->isVisible() && timestamps->isVisible() && fallback->isVisible());
    QVERIFY(planner->onlineRoutingUrl() != QString::fromLatin1(edited));
    QTRY_COMPARE(url->property("text").toString(), planner->onlineRoutingUrl());
    QVERIFY(!vehicle->isVisible());
    QVERIFY(!key->isVisible());
    QVERIFY(!approximationProfile->isVisible());
    QVERIFY(!planner->onlineGpxApproximate());
    QTRY_COMPARE(approximate->width(), provider->width());
    QTRY_VERIFY(approximate->y() > url->y());
    tapRoutingOption(window, touch, approximate);
    if (QTest::currentTestFailed()) return;
    QTRY_VERIFY(planner->onlineGpxApproximate());
    QTRY_VERIFY(approximationProfile->isVisible());
    QCOMPARE(approximationProfile->property("displayText").toString(), QStringLiteral("Current profile"));
    planner->setOnlineGpxApproximationProfile(QStringLiteral("bicycle"));
    QCOMPARE(approximationProfile->property("displayText").toString(), QStringLiteral("Bicycle"));

    selectProvider(window, touch, provider, popup, false);
    if (QTest::currentTestFailed()) return;
    QTRY_COMPARE(planner->routingProvider(), QStringLiteral("graphhopper"));
    QCOMPARE(planner->onlineRoutingUrl(), QString::fromLatin1(edited));
    QTRY_VERIFY(url->isVisible());
    QTRY_COMPARE(url->property("text").toString(), QString::fromLatin1(edited));
    QTRY_VERIFY(!approximate->isVisible() && !approximationProfile->isVisible());
    QCOMPARE(vehicle->property("displayText").toString(), QStringLiteral("Small truck"));
    planner->setVoiceProvider(QStringLiteral("disabled"));
    planner->setRouteRecalculationDistance(100);
    map->setSimulationMode(MapView::Realistic);
    const auto verifySelections = [&] {
        QVERIFY(item("routingProvider") && item("onlineRoutingVehicle") && item("voiceProvider")
                && item("routeRecalculationDistance") && item("navigationSimulationMode"));
        QCOMPARE(item("routingProvider")->property("displayText").toString(), QStringLiteral("GraphHopper online"));
        QCOMPARE(item("onlineRoutingVehicle")->property("displayText").toString(), QStringLiteral("Small truck"));
        QCOMPARE(item("voiceProvider")->property("displayText").toString(), QStringLiteral("Do not use"));
        QCOMPARE(item("routeRecalculationDistance")->property("displayText").toString(), QStringLiteral("100 m"));
        QCOMPARE(item("navigationSimulationMode")->property("displayText").toString(), QStringLiteral("Realistic"));
    };
    verifySelections();
    if (QTest::currentTestFailed()) return;

    QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject *>(QStringLiteral("closeRouteOptions")), "trigger"));
    QTRY_VERIFY(!item("routeOptionsPage"));
    waitForLayers(window);
    if (QTest::currentTestFailed()) return;
    openOptions();
    if (QTest::currentTestFailed()) return;
    verifySelections();
    if (QTest::currentTestFailed()) return;
    QCOMPARE(planner->state(), RoutePlanner::PickStart);
    QCOMPARE(stateChanges.size(), 0);
    QVERIFY(!planner->hasDestination());
    QCOMPARE(planner->points(), points);
    QCOMPARE(settings.value(QStringLiteral("navigation/activeRoute")), activeRoute);
}
