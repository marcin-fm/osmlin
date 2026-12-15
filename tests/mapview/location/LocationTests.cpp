#include <OsmAndCore/QtExtensions.h>

#include "LocationTest.h"
#include "mapview/CheckedTouch.h"
#include "mapview/TestSupport.h"
#include "map/MapView.h"
#include "map/LocationRadius.h"
#include "fixtures/MapDownloadFixtures.h"
#include "settings/ApplicationProfiles.h"
#include "search/CoordinateFormats.h"
#include "map/MapSession.h"

#include <QAccessible>
#include <QClipboard>
#include <QGuiApplication>
#include <QJsonDocument>
#include <QJsonObject>
#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QScopeGuard>
#include <QSettings>
#include <QStyleHints>
#include <QTemporaryDir>
#include <QtTest>

#include <cmath>
#include <limits>

using namespace MapViewTestSupport;
using CheckedTouch::tapControl;

namespace {
thread_local QStringList *locationDiagnosticMessages = nullptr;

void captureLocationDiagnostic(QtMsgType, const QMessageLogContext &context, const QString &message)
{
    if (locationDiagnosticMessages && QByteArrayView(context.category) == "osmlin.location.diagnostic")
        locationDiagnosticMessages->append(message);
}
}

void LocationTest::locationDiagnosticIsOptInAndCoordinateFree()
{
    QStringList messages;
    locationDiagnosticMessages = &messages;
    const auto previousHandler = qInstallMessageHandler(captureLocationDiagnostic);
    const auto previousValue = qgetenv("OSMLIN_LOCATION_DIAGNOSTIC");
    const auto restore = qScopeGuard([&] {
        qInstallMessageHandler(previousHandler);
        locationDiagnosticMessages = nullptr;
        if (previousValue.isNull())
            qunsetenv("OSMLIN_LOCATION_DIAGNOSTIC");
        else
            qputenv("OSMLIN_LOCATION_DIAGNOSTIC", previousValue);
    });

    const auto now = QDateTime::currentDateTimeUtc();
    const QGeoPositionInfo stale(QGeoCoordinate(11.234567, 22.345678), now.addSecs(-7200));
    QGeoPositionInfo recent(QGeoCoordinate(33.456789, 44.567891), now.addSecs(-15));
    recent.setAttribute(QGeoPositionInfo::HorizontalAccuracy, 47.36);
    qunsetenv("OSMLIN_LOCATION_DIAGNOSTIC");
    {
        auto *source = new TestPositionSource;
        source->cached = stale;
        MapLocation location(source);
        QVERIFY(location.startUpdates());
        emit source->positionUpdated(recent);
        QCOMPARE(location.fix(), recent);
    }
    QVERIFY(messages.isEmpty());

    qputenv("OSMLIN_LOCATION_DIAGNOSTIC", "1");
    auto *source = new TestPositionSource;
    source->cached = stale;
    MapLocation location(source);
    QVERIFY(location.startUpdates());
    QVERIFY(!location.fix().isValid());
    emit source->positionUpdated(recent);
    QCOMPARE(location.fix(), recent);
    emit source->positionUpdated(stale);
    location.prepareForSleep(true);
    location.prepareForSleep(false);
    emit source->positionUpdated(recent);
    QVERIFY(!location.fix().isValid());

    const QList<QByteArray> expected = {
        R"({"event":"source","supported_satellite":true,"supported_nonsatellite":true,"preferred_satellite":true,"preferred_nonsatellite":true})",
        R"({"event":"fix","origin":"last_known","result":"stale_initial","valid":true,"displayed":false,"age":"hour_or_more","accuracy":"unknown"})",
        R"({"event":"fix","origin":"update","result":"accepted","valid":true,"displayed":true,"age":"under_minute","accuracy":"under_100m"})",
        R"({"event":"display","valid":true,"estimated":false,"simulated":false})",
        R"({"event":"fix","origin":"update","result":"older","valid":true,"displayed":false,"age":"hour_or_more","accuracy":"unknown"})",
        R"({"event":"sleep"})",
        R"({"event":"display","valid":false,"estimated":false,"simulated":false})",
        R"({"event":"wake"})",
        R"({"event":"source","supported_satellite":true,"supported_nonsatellite":true,"preferred_satellite":true,"preferred_nonsatellite":true})",
        R"({"event":"fix","origin":"update","result":"same_after_wake","valid":true,"displayed":false,"age":"under_minute","accuracy":"under_100m"})",
    };
    const auto prefix = QStringLiteral("OSMLIN_LOCATION_DIAG ");
    QCOMPARE(messages.size(), expected.size());
    for (qsizetype i = 0; i < messages.size(); ++i) {
        QVERIFY(messages[i].startsWith(prefix));
        const auto actual = QJsonDocument::fromJson(messages[i].mid(prefix.size()).toUtf8());
        QVERIFY(actual.isObject());
        QCOMPARE(actual.object(), QJsonDocument::fromJson(expected[i]).object());
    }
}

void LocationTest::locationRadiusProfile()
{
    for (bool moving : {false, true}) {
        for (int option = 0; option <= 3; ++option) {
            QCOMPARE(LocationRadius::visible(option, moving, false, 10),
                     option == 3 || option == (moving ? 2 : 1));
            QVERIFY(!LocationRadius::visible(option, moving, true, 10));
        }
    }
    QVERIFY(!LocationRadius::visible(3, false, false, 0));
    QVERIFY(!LocationRadius::visible(3, false, false, std::numeric_limits<double>::quiet_NaN()));
    QGeoPositionInfo thresholdFix(QGeoCoordinate(1, 1), QDateTime::currentDateTimeUtc());
    thresholdFix.setAttribute(QGeoPositionInfo::Direction, 90);
    thresholdFix.setAttribute(QGeoPositionInfo::GroundSpeed, 0.1);
    LocationRadius::BearingState thresholdBearing;
    QVERIFY(!thresholdBearing.update(thresholdFix, true, false, true));
    QVERIFY(thresholdBearing.update(thresholdFix, true, true, true));
    thresholdFix.setAttribute(QGeoPositionInfo::GroundSpeed, 0.11);
    QVERIFY(thresholdBearing.update(thresholdFix, true, false, true));
    QVERIFY(!thresholdBearing.update(thresholdFix, true, false, false));
    LocationRadius::BearingState bearing;
    QGeoPositionInfo fix(QGeoCoordinate(1, 1), QDateTime::currentDateTimeUtc());
    fix.setAttribute(QGeoPositionInfo::Direction, 90);
    fix.setAttribute(QGeoPositionInfo::GroundSpeed, 1);
    QVERIFY(bearing.update(fix, true, false, true));
    fix.removeAttribute(QGeoPositionInfo::Direction);
    QVERIFY(bearing.update(fix, true, false, true));
    QVERIFY(!bearing.update(fix, true, false, false));
    bearing.reset();
    QVERIFY(!bearing.update(fix, true, false, true));

    // A cached course keeps a directionless routing fix moving, but leaving
    // routing must discard it before routing starts again.
    LocationRadius::BearingState routingTransition;
    fix.setAttribute(QGeoPositionInfo::Direction, 90);
    QVERIFY(routingTransition.update(fix, true, false, true));
    fix.removeAttribute(QGeoPositionInfo::Direction);
    QVERIFY(routingTransition.update(fix, true, false, true));
    QVERIFY(!routingTransition.update(fix, false, false, true));
    QVERIFY(!routingTransition.update(fix, true, false, true));

    // Synthetic course data only: resetting the marker state must discard a
    // cached course, and a later valid course must be usable again.
    LocationRadius::BearingState markerReset;
    fix.setAttribute(QGeoPositionInfo::Direction, 90);
    QVERIFY(markerReset.update(fix, true, false, true));
    fix.removeAttribute(QGeoPositionInfo::Direction);
    QVERIFY(markerReset.update(fix, true, false, true));
    markerReset.reset();
    QVERIFY(!markerReset.update(fix, true, false, true));
    fix.setAttribute(QGeoPositionInfo::Direction, 180);
    QVERIFY(markerReset.update(fix, true, false, true));
    fix.removeAttribute(QGeoPositionInfo::Direction);
    QVERIFY(markerReset.update(fix, true, false, true));

    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto path = directory.filePath(QStringLiteral("radius.ini"));
    {
        QSettings settings(path, QSettings::IniFormat);
        ApplicationProfiles profiles(settings);
        QQuickWindow window;
        MapView map(window.contentItem());
        MapSession session(map, settings, &profiles);
        QCOMPARE(map.locationRadiusVisibility(), 3);
        map.setLocationRadiusVisibility(1);
        profiles.setActive(QStringLiteral("car"));
        QCOMPARE(map.locationRadiusVisibility(), 3);
        map.setLocationRadiusVisibility(2);
        profiles.setActive(QStringLiteral("default"));
        QCOMPARE(map.locationRadiusVisibility(), 1);
        map.setLocationRadiusVisibility(8);
        QCOMPARE(map.locationRadiusVisibility(), 1);
        settings.sync();
        QCOMPARE(settings.status(), QSettings::NoError);
    }
    {
        QSettings settings(path, QSettings::IniFormat);
        ApplicationProfiles profiles(settings);
        QQuickWindow window;
        MapView map(window.contentItem());
        MapSession session(map, settings, &profiles);
        profiles.setActive(QStringLiteral("default"));
        QCOMPARE(map.locationRadiusVisibility(), 1);
        profiles.setActive(QStringLiteral("car"));
        QCOMPARE(map.locationRadiusVisibility(), 2);
        // Removing one profile's saved value restores its default on the
        // next activation without changing the other profile's preference.
        settings.remove(QStringLiteral("map/appearance/car/locationRadiusVisibility"));
        profiles.setActive(QStringLiteral("default"));
        QCOMPARE(map.locationRadiusVisibility(), 1);
        profiles.setActive(QStringLiteral("car"));
        QCOMPARE(map.locationRadiusVisibility(), 3);
        profiles.setActive(QStringLiteral("default"));
        QCOMPARE(map.locationRadiusVisibility(), 1);
        settings.setValue(QStringLiteral("map/appearance/bicycle/locationRadiusVisibility"), QStringLiteral("bad"));
        profiles.setActive(QStringLiteral("bicycle"));
        QCOMPARE(map.locationRadiusVisibility(), 3);
    }
}

void LocationTest::locationWakeWithoutPreviousFixAcceptsQueuedUpdate()
{
    auto *source = new TestPositionSource;
    MapLocation location(source);
    QVERIFY(location.startUpdates());
    location.prepareForSleep(true);
    location.prepareForSleep(false);
    QVERIFY(!location.fix().isValid());

    // GeoClue can queue its cache as an ordinary positionUpdated on start.
    // With no earlier device fix, its payload cannot identify its origin.
    const QGeoPositionInfo update(QGeoCoordinate(1, 1), QDateTime::currentDateTimeUtc());
    QMetaObject::invokeMethod(source, [source, update] { emit source->positionUpdated(update); },
                              Qt::QueuedConnection);
    QTRY_COMPARE(location.fix(), update);
}

void LocationTest::rejectsStaleInitialDeviceFix()
{
    const auto now = QDateTime::currentDateTimeUtc();
    const QGeoPositionInfo stale(QGeoCoordinate(1, 1), now.addSecs(-3600));
    QGeoPositionInfo recent(QGeoCoordinate(2, 2), now.addSecs(-30));
    recent.setAttribute(QGeoPositionInfo::HorizontalAccuracy, 5000);
    auto *source = new TestPositionSource;
    source->cached = stale;
    MapLocation location(source);
    QSignalSpy updates(&location, &MapLocation::devicePositionUpdated);
    QSignalSpy navigation(&location, &MapLocation::positionForNavigation);
    QSignalSpy centers(&location, &MapLocation::centerRequested);
    location.recenter();
    QVERIFY(location.following());
    QVERIFY(!location.fix().isValid());
    emit source->positionUpdated(stale);
    QVERIFY(!location.fix().isValid());
    QCOMPARE(updates.size(), 0);
    QCOMPARE(navigation.size(), 0);
    QCOMPARE(centers.size(), 0);
    QVERIFY(!location.message().isEmpty());
    emit source->positionUpdated(recent);
    QCOMPARE(location.fix(), recent);
    QCOMPARE(updates.size(), 1);
    QCOMPARE(navigation.size(), 1);
    QCOMPARE(centers.size(), 1);
    location.unlink();
    location.recenter();
    QCOMPARE(centers.size(), 2);
    location.beginSimulation();
    location.setSimulatedFix(stale);
    QCOMPARE(location.fix(), stale);
    location.endSimulation();
    QCOMPARE(location.fix(), recent);

    auto *callbackSource = new TestPositionSource;
    MapLocation callbackLocation(callbackSource);
    QSignalSpy callbackUpdates(&callbackLocation, &MapLocation::devicePositionUpdated);
    QSignalSpy callbackNavigation(&callbackLocation, &MapLocation::positionForNavigation);
    QVERIFY(callbackLocation.startUpdates());
    emit callbackSource->positionUpdated(stale);
    QVERIFY(!callbackLocation.fix().isValid());
    QCOMPARE(callbackUpdates.size(), 0);
    QCOMPARE(callbackNavigation.size(), 0);
    emit callbackSource->positionUpdated(recent);
    QCOMPARE(callbackLocation.fix(), recent);
    QCOMPARE(callbackUpdates.size(), 1);
    QCOMPARE(callbackNavigation.size(), 1);
}

void LocationTest::rejectsFutureDatedDeviceFix()
{
    const auto now = QDateTime::currentDateTimeUtc();
    const QGeoPositionInfo future(QGeoCoordinate(1, 1), now.addDays(1));
    const QGeoPositionInfo first(QGeoCoordinate(2, 2), now.addSecs(-30));
    const QGeoPositionInfo current(QGeoCoordinate(3, 3), now);
    auto *source = new TestPositionSource;
    source->cached = future;
    MapLocation location(source);
    const QSignalSpy updates(&location, &MapLocation::devicePositionUpdated);
    const QSignalSpy navigation(&location, &MapLocation::positionForNavigation);
    QVERIFY(location.startUpdates());
    QVERIFY(!location.fix().isValid());
    emit source->positionUpdated(future);
    QVERIFY(!location.fix().isValid());
    QVERIFY(updates.isEmpty());
    QVERIFY(navigation.isEmpty());

    emit source->positionUpdated(first);
    QCOMPARE(location.fix(), first);
    emit source->positionUpdated(future);
    QCOMPARE(location.fix(), first);
    QCOMPARE(updates.size(), 1);
    QCOMPARE(navigation.size(), 1);
    emit source->positionUpdated(current);
    QCOMPARE(location.fix(), current);
    emit source->positionUpdated(first);
    QCOMPARE(location.fix(), current);
    QCOMPARE(updates.size(), 2);
    QCOMPARE(navigation.size(), 2);

    location.prepareForSleep(true);
    location.prepareForSleep(false);
    emit source->positionUpdated(future);
    QVERIFY(!location.fix().isValid());
    const QGeoPositionInfo afterWake(QGeoCoordinate(4, 4), now.addSecs(1));
    emit source->positionUpdated(afterWake);
    QCOMPARE(location.fix(), afterWake);
    QCOMPARE(updates.size(), 3);
}

void LocationTest::showsWideDesktopCompass()
{
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("width"), 1100}, {QStringLiteral("height"), 700}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window);
    window->showMaximized();
    QVERIFY(QTest::qWaitForWindowExposed(window));
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    map->restoreMaps({QUrl::fromLocalFile(QStringLiteral(OSMLIN_TEST_MAP))}, QPointF(24.159547, 56.92607), 16);
    QTRY_VERIFY(map->mapAvailable());
    auto *arrow = sceneItem(window->contentItem(), QStringLiteral("desktopCompassArrow"));
    auto *compass = sceneItem(window->contentItem(), QStringLiteral("mapCompass"));
    QVERIFY(arrow && compass);
    QTRY_VERIFY(window->width() >= 900);
    QTRY_VERIFY(arrow->isVisible());
    QCOMPARE(arrow->property("text").toString(), QStringLiteral("↑"));
    saveScreenshot(window, QStringLiteral("desktop-compass.png"));
    auto *touch = QTest::createTouchDevice();
    const auto point = sceneCenter(compass);
    QTest::touchEvent(window, touch).press(0, point, window);
    QTest::qWait(QGuiApplication::styleHints()->mousePressAndHoldInterval() + 100);
    QTest::touchEvent(window, touch).release(0, point, window);
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("orientation0"))
                && sceneItem(window->contentItem(), QStringLiteral("orientation0"))->isVisible());
}

void LocationTest::locationSuspendDoesNotRestoreStaleFix()
{
    auto *source = new TestPositionSource;
    MapLocation location(source);
    QVERIFY(location.startUpdates());
    source->report(QPointF(1, 1), 1);
    const auto oldFix = location.fix();
    QVERIFY(oldFix.isValid());
    location.beginSimulation();
    location.setSimulatedFix(oldFix);
    location.prepareForSleep(true);
    location.endSimulation();
    QVERIFY(!location.fix().isValid());
    location.setEstimatedFix(oldFix);
    QVERIFY(!location.fix().isValid());
    location.prepareForSleep(false);
    location.setEstimatedFix(oldFix);
    QVERIFY(!location.fix().isValid());
    source->report(QPointF(1, 1), 1);
    QVERIFY(!location.fix().isValid());
    source->report(QPointF(2, 2), 2);
    QVERIFY(location.fix().isValid());
    const auto freshFix = location.fix();
    location.setEstimatedFix(oldFix);
    QCOMPARE(location.fix(), oldFix);
    location.clearEstimatedFix();
    QCOMPARE(location.fix(), freshFix);
    location.beginSimulation();
    location.setSimulatedFix(oldFix);
    location.endSimulation();
    QCOMPARE(location.fix(), freshFix);
}

void LocationTest::locationRequestsAvailableMethods()
{
    auto *source = new TestPositionSource;
    MapLocation location(source);
    QCOMPARE(source->preferredPositioningMethods(), QGeoPositionInfoSource::NoPositioningMethods);
    QVERIFY(location.startUpdates());
    QCOMPARE(source->methodsAtStart, QGeoPositionInfoSource::AllPositioningMethods);
    location.prepareForSleep(true);
    source->setPreferredPositioningMethods(QGeoPositionInfoSource::NoPositioningMethods);
    location.prepareForSleep(false);
    QCOMPARE(source->starts, 2);
    QCOMPARE(source->methodsAtStart, QGeoPositionInfoSource::AllPositioningMethods);
}

void LocationTest::nearbyIgnoresRejectedDeviceFixes()
{
    auto *source = new TestPositionSource;
    MapLocation location(source);
    const QSignalSpy updates(&location, &MapLocation::devicePositionUpdated);
    QVERIFY(location.startUpdates());
    source->report(QPointF(1, 1), 2);
    QCOMPARE(updates.size(), 1);
    source->report(QPointF(2, 2), 1); // Valid but older than the accepted fix.
    QCOMPARE(updates.size(), 1);
    location.prepareForSleep(true);
    source->report(QPointF(3, 3), 3);
    QCOMPARE(updates.size(), 1);
    location.prepareForSleep(false);
    source->report(QPointF(4, 4), 2); // Same timestamp is not fresh after wake.
    QCOMPARE(updates.size(), 1);
    source->report(QPointF(5, 5), 3);
    QCOMPARE(updates.size(), 2);
    QCOMPARE(qvariant_cast<QGeoCoordinate>(updates.last().at(0)), QGeoCoordinate(5, 5, 35));
}

void LocationTest::restoredCenterAndDeviceFixesAreDistinct()
{
    auto *source = new TestPositionSource;
    MapLocation location(source);
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                 {QStringLiteral("location"), QVariant::fromValue(&location)}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window);
    QVERIFY(QTest::qWaitForWindowExposed(window));
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    map->routePlanner()->setAutoZoomScale(RoutePlanner::ZoomOff);
    const QPointF first(24.159547, 56.92607);
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("center.ini")), QSettings::IniFormat);
    settings.setValue(QStringLiteral("map/files"), QStringList{QStringLiteral(OSMLIN_TEST_MAP)});
    settings.setValue(QStringLiteral("map/center"), first);
    settings.setValue(QStringLiteral("map/zoom"), 13);
    MapSession session(*map, settings);
    session.restore();
    QTRY_COMPARE(map->zoom(), 13);
    QTRY_VERIFY(QLineF(map->center(), first).length() < 0.00001);
    QVERIFY(!location.fix().isValid());

    auto *button = sceneItem(window->contentItem(), QStringLiteral("myLocation"));
    QVERIFY(button);
    auto *indicator = sceneItem(button, QStringLiteral("locationFollowingIndicator"));
    QVERIFY(indicator && !indicator->isVisible());
    const QPointF cached(24.17, 56.93);
    source->cached = QGeoPositionInfo(QGeoCoordinate(cached.y(), cached.x()), source->epoch);
    source->cached.setAttribute(QGeoPositionInfo::HorizontalAccuracy, 5000);
    QVERIFY(location.startUpdates());
    QCOMPARE(location.fix(), source->cached);
    QVERIFY(!location.following());
    QVERIFY(QLineF(map->center(), first).length() < 0.00001);

    const auto buttonPoint = sceneCenter(button);
    auto *touch = QTest::createTouchDevice();
    QTest::touchEvent(window, touch).press(0, buttonPoint, window);
    QTest::touchEvent(window, touch).release(0, buttonPoint, window);
    QTRY_VERIFY(location.following());
    QTRY_VERIFY(indicator->isVisible());
    QTRY_VERIFY(QLineF(map->center(), cached).length() < 0.00001);
    QCOMPARE(location.fix().attribute(QGeoPositionInfo::HorizontalAccuracy), 5000.0);
    QCOMPARE(source->starts, 1);
    saveScreenshot(window, QStringLiteral("phone-location-coarse-follow.png"));

    // A more accurate callback older than the cached fix must not recenter the map.
    source->report(first, -1, 5);
    QCOMPARE(location.fix(), source->cached);
    QVERIFY(QLineF(map->center(), cached).length() < 0.00001);

    const QPointF fresh(24.18, 56.94);
    source->report(fresh, 2, 10);
    source->report(first, 1, 5);
    QCOMPARE(location.fix().coordinate(), QGeoCoordinate(fresh.y(), fresh.x(), 35));
    QTRY_VERIFY(QLineF(map->center(), fresh).length() < 0.00001);
}


void LocationTest::restoredCenterWaitsForLocationTouch()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("center.ini")), QSettings::IniFormat);
    const QPointF restored(24.159547, 56.92607);
    const QPointF cached(24.17, 56.93);
    const QPointF newer(24.18, 56.94);
    settings.setValue(QStringLiteral("map/files"), QStringList{QStringLiteral(OSMLIN_TEST_MAP)});
    settings.setValue(QStringLiteral("map/center"), restored);
    settings.setValue(QStringLiteral("map/zoom"), 13);

    auto *source = new TestPositionSource;
    source->cached = QGeoPositionInfo(QGeoCoordinate(cached.y(), cached.x()), source->epoch.addSecs(100));
    source->cached.setAttribute(QGeoPositionInfo::HorizontalAccuracy, 5000);
    MapLocation location(source);
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                 {QStringLiteral("location"), QVariant::fromValue(&location)}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window && QTest::qWaitForWindowExposed(window));
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    map->routePlanner()->setAutoZoomScale(RoutePlanner::ZoomOff);
    MapSession session(*map, settings);
    session.restore();
    QTRY_VERIFY(QLineF(map->center(), restored).length() < 0.00001);
    QVERIFY(!location.fix().isValid());
    QVERIFY(!location.following());

    QVERIFY(location.startUpdates());
    QCOMPARE(location.fix(), source->cached);
    QVERIFY(!location.following());
    QVERIFY(QLineF(map->center(), restored).length() < 0.00001);
    auto *button = sceneItem(window->contentItem(), QStringLiteral("myLocation"));
    QTRY_VERIFY(button && button->isVisible());
    auto *touch = QTest::createTouchDevice();
    const auto point = sceneCenter(button);
    QTest::touchEvent(window, touch).press(0, point, window);
    QTest::touchEvent(window, touch).release(0, point, window);
    QTRY_VERIFY(location.following());
    QTRY_VERIFY(QLineF(map->center(), cached).length() < 0.00001);
    source->report(restored, 99, 5);
    QCOMPARE(location.fix(), source->cached);
    QVERIFY(QLineF(map->center(), cached).length() < 0.00001);
    source->report(newer, 101, 10);
    QCOMPARE(location.fix().coordinate(), QGeoCoordinate(newer.y(), newer.x(), 35));
    QTRY_VERIFY(QLineF(map->center(), newer).length() < 0.00001);
}

void LocationTest::arrivalDistanceProfilesAndThresholds()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("arrival.ini")), QSettings::IniFormat);
    RoutePlanner planner;
    planner.setSettings(settings);
    QCOMPARE(planner.arrivalDistance(), RoutePlanner::ArrivalNormal);
    const double normal = planner.arrivalRadius();
    QCOMPARE(normal, std::round(std::max(12.0, RouteProvider::profileSpeed(QStringLiteral("car")) * 5)));
    const QGeoCoordinate destination(56.9, 24.15);
    const auto point = [](const QGeoCoordinate &c) { return QPointF(c.longitude(), c.latitude()); };
    RouteProvider::Route route;
    route.points = {point(destination.atDistanceAndAzimuth(500, 180)), point(destination)};
    for (const auto choice : {RoutePlanner::ArrivalEarly, RoutePlanner::ArrivalNormal,
                              RoutePlanner::ArrivalLate, RoutePlanner::ArrivalVeryLate}) {
        planner.setArrivalDistance(choice);
        const double radius = planner.arrivalRadius();
        RouteProgress progress;
        progress.reset(route);
        QGeoPositionInfo outside(destination.atDistanceAndAzimuth(radius + 1, 180), QDateTime::currentDateTimeUtc());
        QVERIFY(!progress.advance(outside, route, radius).arrived);
        progress.reset(route);
        QGeoPositionInfo inside(destination.atDistanceAndAzimuth(radius - 1, 180), QDateTime::currentDateTimeUtc());
        QVERIFY(progress.advance(inside, route, radius).arrived);
    }
    QCOMPARE(planner.arrivalRadius(), double(int(normal * 0.25)));
    planner.setProfile(QStringLiteral("bicycle"));
    QCOMPARE(planner.arrivalDistance(), RoutePlanner::ArrivalNormal);
    planner.setArrivalDistance(RoutePlanner::ArrivalEarly);
    RoutePlanner restored;
    restored.setSettings(settings);
    QCOMPARE(restored.arrivalDistance(), RoutePlanner::ArrivalVeryLate);
    restored.setProfile(QStringLiteral("bicycle"));
    QCOMPARE(restored.arrivalDistance(), RoutePlanner::ArrivalEarly);
    settings.setValue(QStringLiteral("navigation/arrivalDistance/bicycle"), 99);
    restored.setSettings(settings);
    QCOMPARE(restored.arrivalDistance(), RoutePlanner::ArrivalNormal);
}

void LocationTest::orientsMapWithTouchAndBearing()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("map.ini")), QSettings::IniFormat);
    settings.setValue(QStringLiteral("map/orientation"), MapView::ManualRotation);
    settings.setValue(QStringLiteral("map/manualAzimuth"), 22);
    settings.setValue(QStringLiteral("map/orientationByProfile/pedestrian/mode"), 99);
    ApplicationProfiles profiles(settings);
    auto *source = new TestPositionSource;
    MapLocation location(source);
    const auto fixture = QUrl::fromLocalFile(QStringLiteral(OSMLIN_TEST_MAP));
    const QPointF first(24.159547, 56.92607);
    float manualAzimuth;
    {
        QQmlApplicationEngine engine;
        engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                     {QStringLiteral("profiles"), QVariant::fromValue(&profiles)},
                                     {QStringLiteral("location"), QVariant::fromValue(&location)}});
        engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
        QCOMPARE(engine.rootObjects().size(), 1);
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
        QVERIFY(window);
        QVERIFY(QTest::qWaitForWindowExposed(window));
        auto *map = window->findChild<MapView *>();
        QVERIFY(map);
        MapSession session(*map, settings, &profiles);
        map->restoreMaps({fixture}, first, 16);
        QTRY_COMPARE(map->zoom(), 16);
        QCOMPARE(map->orientation(), MapView::ManualRotation);
        QTRY_COMPARE(map->azimuth(), 22);
        auto *compassIcon = sceneItem(window->contentItem(), QStringLiteral("compactCompassIcon"));
        QVERIFY(compassIcon && compassIcon->isVisible());
        map->setPalette(MapView::Day);
        QTRY_VERIFY(compassIcon->property("source").toUrl().toString().endsWith(QStringLiteral("compass-manual-day.svg")));
        QTRY_COMPARE(compassIcon->property("status").toInt(), 1);
        QTRY_COMPARE(compassIcon->rotation(), -map->azimuth());
        saveScreenshot(window, QStringLiteral("phone-compass-day.png"));
        map->setPalette(MapView::Night);
        QTRY_VERIFY(compassIcon->property("source").toUrl().toString().endsWith(QStringLiteral("compass-manual-night.svg")));
        QTRY_COMPARE(compassIcon->property("status").toInt(), 1);
        saveScreenshot(window, QStringLiteral("phone-compass-night.png"));
        map->setPalette(MapView::Day);
        const auto center = sceneCenter(map);
        auto *touch = QTest::createTouchDevice();
        const auto rotate = [&] {
            QTest::touchEvent(window, touch).press(0, center - QPoint(70, 0), window)
                .press(1, center + QPoint(70, 0), window);
            QTest::touchEvent(window, touch).move(0, center - QPoint(64, 29), window)
                .move(1, center + QPoint(64, 29), window);
            QTest::qWait(35);
            QTest::touchEvent(window, touch).move(0, center - QPoint(35, 61), window)
                .move(1, center + QPoint(35, 61), window);
            QTest::qWait(35);
            QTest::touchEvent(window, touch).move(0, center - QPoint(0, 70), window)
                .move(1, center + QPoint(0, 70), window);
            QTest::qWait(35);
            QTest::touchEvent(window, touch).release(0, center - QPoint(0, 70), window)
                .release(1, center + QPoint(0, 70), window);
        };
        rotate();
        QTRY_VERIFY(std::abs(map->manualAzimuth() - 22) > 10);
        manualAzimuth = map->manualAzimuth();
        QCOMPARE(map->orientation(), MapView::ManualRotation);
        QCOMPARE(map->zoom(), 16);
        QTRY_COMPARE(map->azimuth(), manualAzimuth);
        saveScreenshot(window, QStringLiteral("phone-oriented.png"));

        auto *compass = sceneItem(window->contentItem(), QStringLiteral("mapCompass"));
        QVERIFY(compass);
        const auto compassPoint = sceneCenter(compass);
        QTest::touchEvent(window, touch).press(0, compassPoint, window);
        QTest::qWait(QGuiApplication::styleHints()->mousePressAndHoldInterval() + 100);
        QTest::touchEvent(window, touch).release(0, compassPoint, window);
        auto *north = sceneItem(window->contentItem(), QStringLiteral("orientation0"));
        QVERIFY(north);
        QTest::touchEvent(window, touch).press(0, sceneCenter(north), window);
        QTest::touchEvent(window, touch).release(0, sceneCenter(north), window);
        QTRY_COMPARE(map->orientation(), MapView::NorthUp);
        QTRY_COMPARE(map->azimuth(), 0);
        QTRY_VERIFY(compassIcon->property("source").toUrl().toString().endsWith(QStringLiteral("compass-north-day.svg")));
        QTRY_COMPARE(compassIcon->property("status").toInt(), 1);
        saveScreenshot(window, QStringLiteral("phone-compass-north-day.png"));
        map->setPalette(MapView::Night);
        QTRY_VERIFY(compassIcon->property("source").toUrl().toString().endsWith(QStringLiteral("compass-north-night.svg")));
        QTRY_COMPARE(compassIcon->property("status").toInt(), 1);
        saveScreenshot(window, QStringLiteral("phone-compass-north-night.png"));
        map->setPalette(MapView::Day);
        rotate();
        QTest::qWait(100);
        QCOMPARE(map->azimuth(), 0);

        location.recenter();
        map->setOrientation(MapView::MovementDirection);
        QTRY_VERIFY(compassIcon->property("source").toUrl().toString().endsWith(QStringLiteral("compass-bearing-day.svg")));
        QTRY_COMPARE(compassIcon->property("status").toInt(), 1);
        saveScreenshot(window, QStringLiteral("phone-compass-bearing-day.png"));
        map->setPalette(MapView::Night);
        QTRY_VERIFY(compassIcon->property("source").toUrl().toString().endsWith(QStringLiteral("compass-bearing-night.svg")));
        QTRY_COMPARE(compassIcon->property("status").toInt(), 1);
        saveScreenshot(window, QStringLiteral("phone-compass-bearing-night.png"));
        map->setPalette(MapView::Day);
        map->setOrientation(MapView::CompassDirection);
        QTRY_VERIFY(compassIcon->property("source").toUrl().toString().endsWith(QStringLiteral("compass-direction-day.svg")));
        QTRY_COMPARE(compassIcon->property("status").toInt(), 1);
        saveScreenshot(window, QStringLiteral("phone-compass-direction-day.png"));
        map->setPalette(MapView::Night);
        QTRY_VERIFY(compassIcon->property("source").toUrl().toString().endsWith(QStringLiteral("compass-direction-night.svg")));
        QTRY_COMPARE(compassIcon->property("status").toInt(), 1);
        saveScreenshot(window, QStringLiteral("phone-compass-direction-night.png"));
        map->setPalette(MapView::Day);
        map->setOrientation(MapView::MovementDirection);
        source->report(first, 1, 10, 87);
        QTRY_COMPARE(map->azimuth(), 87);
        source->report(first, 2, 10, 0);
        QTest::qWait(100);
        QCOMPARE(map->azimuth(), 87);
        map->setOrientation(MapView::ManualRotation);
        QTRY_COMPARE(map->azimuth(), manualAzimuth);

        profiles.setActive(QStringLiteral("car"));
        QCOMPARE(map->orientation(), MapView::MovementDirection);
        QTRY_COMPARE(map->azimuth(), 0);
        source->report(first, 3, 10, 64);
        QTRY_COMPARE(map->azimuth(), 64);
        source->report(first, 4, 10, 66);
        QTest::qWait(100);
        QCOMPARE(map->azimuth(), 64);
        profiles.setActive(QStringLiteral("bicycle"));
        QCOMPARE(map->orientation(), MapView::MovementDirection);
        QTRY_COMPARE(map->azimuth(), 0);
        profiles.setActive(QStringLiteral("pedestrian"));
        QCOMPARE(map->orientation(), MapView::NorthUp);

        const auto item = [window](const char *name) {
            return sceneItem(window->contentItem(), QString::fromLatin1(name));
        };
        auto *action = window->findChild<QObject *>(QStringLiteral("profilesAction"));
        QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
        QTRY_VERIFY(item("profileMapOrientationMobile") && item("profileMapOrientationMobile")->isVisible());
        QVERIFY(item("profileMapOrientation") && !item("profileMapOrientation")->isVisible());
        waitForLayers(window);
        if (QTest::currentTestFailed())
            return;
        QVERIFY(tapControl(window, touch, item("profileMapOrientationMobile")));
        auto *sheet = window->findChild<QObject *>(QStringLiteral("profileOrientationSheet"));
        QVERIFY(sheet);
        QTRY_VERIFY(sheet->property("opened").toBool());
        auto *choices = qvariant_cast<QQuickItem *>(sheet->property("contentItem"));
        QVERIFY(choices);
        for (int mode = MapView::NorthUp; mode <= MapView::ManualRotation; ++mode) {
            const auto name = QStringLiteral("profileOrientationChoice-%1").arg(mode);
            QTRY_VERIFY(sceneItem(choices, name));
            auto *choice = sceneItem(choices, name);
            QCOMPARE(choice->property("checked").toBool(), mode == MapView::NorthUp);
            auto *icon = sceneItem(choice, QStringLiteral("profileOrientationIcon"));
            QVERIFY(icon);
            QTRY_COMPARE(icon->property("status").toInt(), 1);
        }
        saveScreenshot(window, QStringLiteral("phone-profile-orientation-choices.png"));
        QVERIFY(tapControl(window, touch, sceneItem(choices, QStringLiteral("profileOrientationChoice-3"))));
        QTRY_VERIFY(!sheet->property("opened").toBool());
        QTRY_COMPARE(map->orientation(), MapView::ManualRotation);
        QTRY_COMPARE(map->azimuth(), 0);
        saveScreenshot(window, QStringLiteral("phone-profile-orientation.png"));
        QVERIFY(QMetaObject::invokeMethod(item("profilesPage"), "closeRequested"));
        waitForLayers(window);
        if (QTest::currentTestFailed())
            return;
        profiles.setActive(QStringLiteral("car"));
        QCOMPARE(map->orientation(), MapView::MovementDirection);
        QTRY_COMPARE(map->azimuth(), 64);
        profiles.setActive(QStringLiteral("default"));
        QCOMPARE(map->orientation(), MapView::ManualRotation);
        QTRY_COMPARE(map->azimuth(), manualAzimuth);
    }

    QQuickWindow window;
    window.resize(390, 720);
    MapView map(window.contentItem());
    map.setSize(window.size());
    MapSession session(map, settings, &profiles);
    session.restore();
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    QTRY_COMPARE(map.openedMaps(), QList<QUrl>{fixture});
    QTRY_COMPARE(map.azimuth(), manualAzimuth);
    profiles.setActive(QStringLiteral("pedestrian"));
    QCOMPARE(map.orientation(), MapView::ManualRotation);
    QTRY_COMPARE(map.azimuth(), 0);
    profiles.setActive(QStringLiteral("car"));
    QCOMPARE(map.orientation(), MapView::MovementDirection);
    QTRY_COMPARE(map.azimuth(), 64);
}

void LocationTest::selectsMapOrientationOnDesktop()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("desktop-orientation.ini")), QSettings::IniFormat);
    settings.setValue(QStringLiteral("map/orientation"), MapView::NorthUp);
    ApplicationProfiles profiles(settings);
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("width"), 1280}, {QStringLiteral("height"), 800},
                                 {QStringLiteral("profiles"), QVariant::fromValue(&profiles)}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window && QTest::qWaitForWindowActive(window));
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    MapSession session(*map, settings, &profiles);
    const auto fixture = QUrl::fromLocalFile(QStringLiteral(OSMLIN_TEST_MAP));
    map->restoreMaps({fixture}, QPointF(24.159547, 56.92607), 16);
    QTRY_COMPARE(map->openedMaps(), QList<QUrl>{fixture});
    QCOMPARE(map->orientation(), MapView::NorthUp);

    auto *action = window->findChild<QObject *>(QStringLiteral("profilesAction"));
    QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
    auto *content = window->contentItem();
    const auto comboName = QStringLiteral("profileMapOrientation");
    QTRY_VERIFY(sceneItem(content, comboName) && sceneItem(content, comboName)->isVisible());
    auto *mobile = sceneItem(content, QStringLiteral("profileMapOrientationMobile"));
    QVERIFY(mobile && !mobile->isVisible());
    waitForLayers(window);
    if (QTest::currentTestFailed())
        return;
    auto *combo = sceneItem(content, comboName);
    revealControl(combo);
    QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, sceneCenter(combo));
    auto *popup = combo->property("popup").value<QObject *>();
    QVERIFY(popup);
    QTRY_VERIFY(popup->property("opened").toBool());
    auto *choices = qvariant_cast<QQuickItem *>(popup->property("contentItem"));
    QVERIFY(choices);
    const auto manualName = QStringLiteral("profileMapOrientation-%1").arg(MapView::ManualRotation);
    QTRY_VERIFY(sceneItem(choices, manualName) && sceneItem(choices, manualName)->isVisible());
    QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, sceneCenter(sceneItem(choices, manualName)));
    QTRY_VERIFY(!popup->property("opened").toBool());
    QTRY_COMPARE(map->orientation(), MapView::ManualRotation);
    QTRY_COMPARE(map->azimuth(), 0);
}
