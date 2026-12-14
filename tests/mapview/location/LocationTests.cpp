#include <OsmAndCore/QtExtensions.h>

#include "LocationTest.h"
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
#include <QSensorBackend>
#include <QSensorManager>
#include <QSettings>
#include <QStyleHints>
#include <QTemporaryDir>
#include <QtTest>

#include <cmath>
#include <limits>

using namespace MapViewTestSupport;

namespace {
class TestCompass : public QSensorBackend
{
public:
    explicit TestCompass(QSensor *sensor) : QSensorBackend(sensor), reading(setReading<QCompassReading>(nullptr)) {}
    void start() override { ++starts; }
    void stop() override { ++stops; }
    void report(double angle) {
        reading->setTimestamp(++timestamp);
        reading->setAzimuth(angle);
        newReadingAvailable();
    }
    QCompassReading *reading;
    quint64 timestamp = 0;
    int starts = 0;
    int stops = 0;
};
class TestCompassFactory : public QSensorBackendFactory
{
public:
    QSensorBackend *createBackend(QSensor *sensor) override {
        backend = new TestCompass(sensor);
        return backend;
    }
    TestCompass *backend = nullptr;
};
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

void LocationTest::followsLocationWithTouch()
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
    const auto fixture = QUrl::fromLocalFile(QStringLiteral(OSMLIN_TEST_MAP));
    const QPointF first(24.159547, 56.92607);
    map->restoreMaps({fixture}, first, 13);
    QTRY_COMPARE(map->zoom(), 13);

    auto *button = sceneItem(window->contentItem(), QStringLiteral("myLocation"));
    QVERIFY(button);
    auto *indicator = sceneItem(button, QStringLiteral("locationFollowingIndicator"));
    QVERIFY(indicator && !indicator->isVisible());
    const auto buttonPoint = sceneCenter(button);
    auto *touch = QTest::createTouchDevice();
    QTest::touchEvent(window, touch).press(0, buttonPoint, window);
    QTest::touchEvent(window, touch).release(0, buttonPoint, window);
    QTRY_VERIFY(location.following());
    QTRY_VERIFY(indicator->isVisible());
    QVERIFY(!location.message().isEmpty());
    QCOMPARE(source->starts, 1);

    const QPointF second(24.1612, 56.92632);
    source->report(first, 1);
    source->report(second, 2);
    QTRY_VERIFY(QLineF(map->center(), second).length() < 0.00001);
    QCOMPARE(map->zoom(), 15);
    QVERIFY(location.message().isEmpty());
    const auto size = map->size() / 2;
    map->zoomAt(QPointF(size.width(), size.height()), 1);
    QTRY_COMPARE(map->zoom(), 16);
    QVERIFY(location.following());
    QTRY_VERIFY(showsRoute(mapImage(window))); // Same blue as the route stroke, no route active.
    saveScreenshot(window, QStringLiteral("phone-location.png"));

    // Keep an on-route fix and the viewport fixed while projection is toggled.
    // The marker itself stays put; the pixels outside it are the accuracy circle.
    QTemporaryDir routeDirectory;
    QVERIFY(routeDirectory.isValid());
    const auto routePath = routeDirectory.filePath(QStringLiteral("circle.gpx"));
    QVERIFY(MapDownloadFixtures::writeFile(routePath, QByteArrayLiteral(
        R"(<gpx version="1.1" xmlns="http://www.topografix.com/GPX/1/1"><trk><trkseg><trkpt lat="56.92632" lon="24.15"/><trkpt lat="56.92632" lon="24.17"/></trkseg></trk></gpx>)")));
    Tracks routeTracks(routeDirectory.filePath(QStringLiteral("tracks")));
    QVERIFY(routeTracks.importGpx(QUrl::fromLocalFile(routePath)));
    auto *planner = map->routePlanner();
    planner->setProfile(QStringLiteral("car"));
    QVERIFY(planner->followTrack(&routeTracks, 0, -1, -1, {}));
    QTRY_COMPARE(planner->state(), RoutePlanner::Ready);
    source->report(second, 3, 0, -1, 0);
    QTRY_COMPARE(location.fix().attribute(QGeoPositionInfo::HorizontalAccuracy), 0.0);
    QTest::qWait(1000);
    const QImage restingWithoutRadius = mapImage(window).convertToFormat(QImage::Format_RGB32);
    source->report(second, 4, 40, -1, 0);
    QTRY_COMPARE(location.fix().attribute(QGeoPositionInfo::HorizontalAccuracy), 40.0);
    const auto pixelDifference = [](const QImage &reference, const QImage &frame) {
        const auto image = frame.convertToFormat(QImage::Format_RGB32);
        if (image.size() != reference.size())
            return 0;
        int changed = 0;
        const QPoint center(image.width() / 2, image.height() / 2);
        for (int y = 0; y < image.height(); ++y)
            for (int x = 0; x < image.width(); ++x) {
                if (qAbs(x - center.x()) < 25 && qAbs(y - center.y()) < 25)
                    continue;
                const auto a = image.pixel(x, y);
                const auto b = reference.pixel(x, y);
                if (qAbs(qRed(a) - qRed(b)) + qAbs(qGreen(a) - qGreen(b))
                        + qAbs(qBlue(a) - qBlue(b)) > 30)
                    ++changed;
            }
        return changed;
    };
    QTRY_VERIFY_WITH_TIMEOUT(pixelDifference(restingWithoutRadius, mapImage(window)) > 100, 10000);
    saveScreenshot(window, QStringLiteral("phone-location-circle-resting.png"));
    map->setLocationRadiusVisibility(0);
    QTRY_VERIFY_WITH_TIMEOUT(pixelDifference(restingWithoutRadius, mapImage(window)) < 100, 10000);
    QTest::qWait(500);
    const QImage radiusOff = mapImage(window).convertToFormat(QImage::Format_RGB32);
    saveScreenshot(window, QStringLiteral("phone-stationary-radius-off.png"));
    const auto ringDifference = [&radiusOff](const QImage &frame) {
        const auto image = frame.convertToFormat(QImage::Format_RGB32);
        if (image.size() != radiusOff.size())
            return 0;
        int changed = 0;
        const QPoint center(image.width() / 2, image.height() / 2);
        for (int y = 0; y < image.height(); ++y)
            for (int x = 0; x < image.width(); ++x) {
                const int dx = x - center.x(), dy = y - center.y();
                const int distanceSquared = dx * dx + dy * dy;
                if (distanceSquared < 25 * 25 || distanceSquared > 75 * 75)
                    continue;
                const auto a = image.pixel(x, y), b = radiusOff.pixel(x, y);
                if (qAbs(qRed(a) - qRed(b)) + qAbs(qGreen(a) - qGreen(b))
                        + qAbs(qBlue(a) - qBlue(b)) > 30)
                    ++changed;
            }
        return changed;
    };
    QTest::qWait(500);
    QVERIFY(ringDifference(mapImage(window)) < 100);
    map->setLocationRadiusVisibility(3);
    QTRY_VERIFY_WITH_TIMEOUT(pixelDifference(restingWithoutRadius, mapImage(window)) > 100, 10000);
    QTRY_VERIFY_WITH_TIMEOUT(ringDifference(mapImage(window)) > 100, 10000);
    saveScreenshot(window, QStringLiteral("phone-stationary-radius-on.png"));
    map->setLocationRadiusVisibility(0);
    QTRY_VERIFY_WITH_TIMEOUT(ringDifference(mapImage(window)) < 100, 10000);
    saveScreenshot(window, QStringLiteral("phone-stationary-radius-off-again.png"));
    map->setLocationRadiusVisibility(3);
    QTRY_VERIFY_WITH_TIMEOUT(ringDifference(mapImage(window)) > 100, 10000);
    planner->startGuidance();
    bool snapped = false;
    QTRY_VERIFY((planner->displayPosition(location.fix(), &snapped), snapped));
    QTest::qWait(1000);
    const QImage withoutRadius = mapImage(window).convertToFormat(QImage::Format_RGB32);
    QVERIFY(!withoutRadius.isNull());
    saveScreenshot(window, QStringLiteral("phone-location-circle-snapped.png"));
    const auto changedPixels = [&withoutRadius, &pixelDifference](const QImage &frame) {
        return pixelDifference(withoutRadius, frame);
    };
    planner->setSnapToRoad(false);
    QTRY_VERIFY_WITH_TIMEOUT(changedPixels(mapImage(window)) > 100, 10000);
    saveScreenshot(window, QStringLiteral("phone-location-circle-unsnapped.png"));
    planner->setSnapToRoad(true);
    QTRY_VERIFY_WITH_TIMEOUT(changedPixels(mapImage(window)) < 100, 10000);
    planner->setSnapToRoad(false);
    QTRY_VERIFY_WITH_TIMEOUT(changedPixels(mapImage(window)) > 100, 10000);
    location.prepareForSleep(true);
    QTRY_VERIFY_WITH_TIMEOUT(changedPixels(mapImage(window)) < 100, 10000);
    saveScreenshot(window, QStringLiteral("phone-location-circle-lost.png"));
    location.prepareForSleep(false);
    source->report(second, 5, 40, -1, 0);
    QTRY_VERIFY_WITH_TIMEOUT(changedPixels(mapImage(window)) > 100, 10000);
    saveScreenshot(window, QStringLiteral("phone-location-circle-restored.png"));
    planner->stopGuidance();

    const auto center = sceneCenter(map);
    QTest::touchEvent(window, touch).press(0, center, window);
    QTest::touchEvent(window, touch).move(0, center + QPoint(40, 35), window);
    QTRY_VERIFY(!location.following());
    QTRY_VERIFY(!indicator->isVisible());
    QTest::touchEvent(window, touch).move(0, center + QPoint(80, 65), window);
    QTRY_VERIFY(QLineF(map->center(), second).length() > 0.0001);
    QTest::touchEvent(window, touch).release(0, center + QPoint(80, 65), window);
    QTest::qWait(100);
    const auto panned = map->center();
    source->report(first, 6);
    source->report(second, 2); // Ignore an out-of-order update.
    QCOMPARE(location.fix().coordinate(), QGeoCoordinate(first.y(), first.x(), 35));
    QCOMPARE(map->center(), panned);

    const auto currentButtonPoint = sceneCenter(button);
    QTest::touchEvent(window, touch).press(0, currentButtonPoint, window);
    QTest::touchEvent(window, touch).release(0, currentButtonPoint, window);
    QTRY_VERIFY(location.following());
    QTRY_VERIFY(QLineF(map->center(), first).length() < 0.00001);
    QCOMPARE(map->zoom(), 16);
    QCOMPARE(source->starts, 2);
    location.prepareForSleep(true);
    QCOMPARE(source->stops, 2);
    QVERIFY(location.following());
    QVERIFY(!location.fix().isValid());
    source->report(second, 7);
    QVERIFY(!location.fix().isValid());
    location.prepareForSleep(false);
    QCOMPARE(source->starts, 3);
    source->report(first, 6);
    QVERIFY(!location.fix().isValid());
    source->report(second, 8);
    QTRY_VERIFY(QLineF(map->center(), second).length() < 0.00001);
    emit source->errorOccurred(QGeoPositionInfoSource::AccessError);
    QVERIFY(!location.following());
    QCOMPARE(location.message(), QStringLiteral("Location access is unavailable. Check location permissions and services."));
}

void LocationTest::filtersSpeedsForAutoZoom()
{
    NavigationZoom zoom;
    QVERIFY(!zoom.lookAhead(0, NavigationZoom::far, {}));
    QVERIFY(!zoom.lookAhead(20, NavigationZoom::far, {}));
    QCOMPARE(zoom.lookAhead(22, NavigationZoom::far, {}), std::optional(20 * 45 / 1.4));
    QVERIFY(!zoom.lookAhead(21, NavigationZoom::far, {})); // Noise reverses the trend.
    QVERIFY(!zoom.lookAhead(qQNaN(), NavigationZoom::far, {}));
    QCOMPARE(zoom.lookAhead(20, NavigationZoom::close, {{1, 25}}), std::optional(50.0));
    QCOMPARE(zoom.lookAhead(19, NavigationZoom::farthest, {{1, 900}}), std::optional(900.0));
    QCOMPARE(zoom.lookAhead(18, NavigationZoom::farthest, {{2, 1000}}), std::optional(19 * 45.0));
    zoom.reset();
    QVERIFY(!zoom.lookAhead(10, NavigationZoom::far, {}));
}

void LocationTest::autoZoomsWhileFollowing()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("navigation.ini")), QSettings::IniFormat);
    auto *source = new TestPositionSource;
    MapLocation location(source);
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                 {QStringLiteral("location"), QVariant::fromValue(&location)}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window && QTest::qWaitForWindowActive(window));
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    auto *planner = map->routePlanner();
    planner->setSettings(settings);
    QCOMPARE(planner->autoZoomScale(), RoutePlanner::ZoomFar);
    const auto fixture = QUrl::fromLocalFile(QStringLiteral(OSMLIN_TEST_MAP));
    const QPointF first(24.159547, 56.92607);
    map->restoreMaps({fixture}, first, 13);
    QTRY_COMPARE(map->zoom(), 13);

    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    auto *touch = QTest::createTouchDevice();
    const auto tap = [window, touch](QQuickItem *control) {
        const auto point = sceneCenter(control);
        QTest::touchEvent(window, touch).press(0, point, window);
        QTest::touchEvent(window, touch).release(0, point, window);
    };
    QTRY_VERIFY(item("myLocation") && item("myLocation")->isVisible());
    tap(item("myLocation"));
    QTRY_VERIFY(location.following());
    source->report(first, 1, 5, 90, 0);
    QTRY_COMPARE(map->zoom(), 15);
    source->report(first, 2, 5, 90, 40);
    source->report(first, 3, 5, 90, 42);
    QTRY_VERIFY_WITH_TIMEOUT(map->zoom() < 14.85, 5000);
    QVERIFY(QLineF(map->center(), first).length() < 0.00001);
    saveScreenshot(window, QStringLiteral("phone-auto-zoom.png"));

    const auto beforeManualZoom = map->zoom();
    map->zoomAt(QPointF(map->width() / 2, map->height() / 2), 1);
    QTRY_VERIFY2(map->zoom() > beforeManualZoom + 0.8,
                 qPrintable(QStringLiteral("Zoom before input: %1; after: %2").arg(beforeManualZoom).arg(map->zoom())));
    const auto manualZoom = map->zoom();
    source->report(first, 4, 5, 90, 45);
    source->report(first, 5, 5, 90, 48);
    QTest::qWait(500);
    QCOMPARE(map->zoom(), manualZoom);
    QVERIFY(location.following());

    planner->beginFrom(first);
    planner->choosePoint({24.169659, 56.923128});
    QTRY_COMPARE_WITH_TIMEOUT(planner->state(), RoutePlanner::Ready, 15000);
    QTRY_VERIFY(item("routeOptions") && item("routeOptions")->isVisible());
    tap(item("routeOptions"));
    continueToRouteOptions(window, touch);
    QTRY_VERIFY(item("autoZoomScale") && item("autoZoomScale")->isVisible());
    waitForLayers(window);
    QTRY_VERIFY(item("temporaryLimitationsOption") && item("temporaryLimitationsOption")->isVisible());
    QVERIFY(item("temporaryLimitationsOption")->property("checked").toBool());
    tap(item("temporaryLimitationsOption"));
    QTRY_VERIFY(!planner->considerTemporaryLimitations());
    QTRY_COMPARE_WITH_TIMEOUT(planner->state(), RoutePlanner::Ready, 15000);
    saveScreenshot(window, QStringLiteral("phone-route-conditional-limits.png"));
    auto *mobileMethod = item("routeCalculationMethodMobile");
    QVERIFY(mobileMethod);
    if (mobileMethod->isVisible()) {
        tap(mobileMethod);
        auto *methodSheet = window->findChild<QObject *>(QStringLiteral("routeCalculationMethodSheet"));
        QVERIFY(methodSheet);
        QTRY_VERIFY(methodSheet->property("opened").toBool());
        auto *methods = qvariant_cast<QQuickItem *>(methodSheet->property("contentItem"));
        QVERIFY(methods);
        for (int i = 0; i < 3; ++i) {
            const auto name = QStringLiteral("routeCalculationSheetChoice-%1").arg(i);
            QTRY_VERIFY(sceneItem(methods, name));
            const auto description = QStringLiteral("routeCalculationSheetDescription-%1").arg(i);
            QVERIFY(sceneItem(methods, description));
            QVERIFY(!sceneItem(methods, description)->property("text").toString().isEmpty());
        }
        auto *standard = sceneItem(methods, QStringLiteral("routeCalculationSheetChoice-1"));
        QVERIFY(sceneItem(methods, QStringLiteral("routeCalculationSheetDescription-1"))
                    ->property("text").toString().contains(QStringLiteral("different dates")));
        saveScreenshot(window, QStringLiteral("phone-route-method-sheet.png"));
        tap(standard);
        QTRY_VERIFY(!methodSheet->property("opened").toBool());
        QTRY_COMPARE(planner->calculationMethod(), RoutePlanner::StandardOnly);
        tap(mobileMethod);
        QTRY_VERIFY(methodSheet->property("opened").toBool());
        standard = sceneItem(methods, QStringLiteral("routeCalculationSheetChoice-1"));
        QVERIFY(standard && standard->property("checked").toBool());
        tap(standard);
        QTRY_VERIFY(!methodSheet->property("opened").toBool());
    } else {
        QTRY_VERIFY(item("routeCalculationMethod") && item("routeCalculationMethod")->isVisible());
        tap(item("routeCalculationMethod"));
        auto *methodPopup = qvariant_cast<QObject *>(item("routeCalculationMethod")->property("popup"));
        QVERIFY(methodPopup);
        QTRY_VERIFY(methodPopup->property("opened").toBool());
        auto *methods = qvariant_cast<QQuickItem *>(methodPopup->property("contentItem"));
        QTRY_VERIFY(sceneItem(methods, QStringLiteral("routeCalculationMethod-1")));
        tap(sceneItem(methods, QStringLiteral("routeCalculationMethod-1")));
    }
    QTRY_COMPARE(planner->calculationMethod(), RoutePlanner::StandardOnly);
    QTRY_COMPARE_WITH_TIMEOUT(planner->state(), RoutePlanner::Ready, 15000);
    saveScreenshot(window, QStringLiteral("phone-route-method-settings.png"));
    auto *optionsList = item("routeOptionsPage")->property("flickable").value<QQuickItem *>();
    QVERIFY(optionsList);
    auto *zoomChoice = item("autoZoomScale");
    const auto zoomPoint = zoomChoice->mapToItem(optionsList, QPointF(0, zoomChoice->height() / 2));
    optionsList->setProperty("contentY",
                             optionsList->property("contentY").toReal() + zoomPoint.y() - optionsList->height() / 2);
    tap(zoomChoice);
    auto *popup = qvariant_cast<QObject *>(item("autoZoomScale")->property("popup"));
    QVERIFY(popup);
    QTRY_VERIFY(popup->property("opened").toBool());
    auto *choices = qvariant_cast<QQuickItem *>(popup->property("contentItem"));
    QTRY_VERIFY(sceneItem(choices, QStringLiteral("autoZoomScale-1")));
    tap(sceneItem(choices, QStringLiteral("autoZoomScale-1")));
    QTRY_COMPARE(planner->autoZoomScale(), RoutePlanner::ZoomClose);
    saveScreenshot(window, QStringLiteral("phone-auto-zoom-settings.png"));
    planner->setAvailableVoiceEngines({QStringLiteral("test-engine")});
    auto *voice = item("voiceProvider");
    QVERIFY(voice);
    const auto voicePoint = voice->mapToItem(optionsList, QPointF(0, voice->height() / 2));
    optionsList->setProperty("contentY",
                             optionsList->property("contentY").toReal() + voicePoint.y() - optionsList->height() / 2);
    tap(voice);
    auto *voicePopup = qvariant_cast<QObject *>(voice->property("popup"));
    QVERIFY(voicePopup);
    QTRY_VERIFY(voicePopup->property("opened").toBool());
    auto *voiceChoices = qvariant_cast<QQuickItem *>(voicePopup->property("contentItem"));
    QTRY_VERIFY(sceneItem(voiceChoices, QStringLiteral("voiceProvider-1")));
    tap(sceneItem(voiceChoices, QStringLiteral("voiceProvider-1")));
    QTRY_COMPARE(planner->voiceProvider(), QStringLiteral("disabled"));
    QVERIFY(!planner->voiceMuted());
    saveScreenshot(window, QStringLiteral("phone-voice-provider.png"));
    tap(voice);
    QTRY_VERIFY(voicePopup->property("opened").toBool());
    QTRY_VERIFY(sceneItem(voiceChoices, QStringLiteral("voiceProvider-2")));
    tap(sceneItem(voiceChoices, QStringLiteral("voiceProvider-2")));
    QTRY_COMPARE(planner->voiceProvider(), QStringLiteral("test-engine"));
    auto *streets = item("speakStreetNamesOption");
    QVERIFY(streets);
    const auto streetPoint = streets->mapToItem(optionsList, QPointF(0, streets->height() / 2));
    optionsList->setProperty("contentY",
                             optionsList->property("contentY").toReal() + streetPoint.y() - optionsList->height() / 2);
    QVERIFY(streets->property("checked").toBool());
    tap(streets);
    QTRY_VERIFY(!planner->speakStreetNames());
    saveScreenshot(window, QStringLiteral("phone-speak-street-names.png"));
    auto *follow = item("autoFollowDelay");
    QVERIFY(follow);
    const auto followPoint = follow->mapToItem(optionsList, QPointF(0, follow->height() / 2));
    optionsList->setProperty("contentY",
                             optionsList->property("contentY").toReal() + followPoint.y() - optionsList->height() / 2);
    tap(follow);
    auto *followPopup = qvariant_cast<QObject *>(follow->property("popup"));
    QVERIFY(followPopup);
    QTRY_VERIFY(followPopup->property("opened").toBool());
    auto *followChoices = qvariant_cast<QQuickItem *>(followPopup->property("contentItem"));
    QTRY_VERIFY(sceneItem(followChoices, QStringLiteral("autoFollowDelay-1")));
    tap(sceneItem(followChoices, QStringLiteral("autoFollowDelay-1")));
    QTRY_COMPARE(planner->autoFollowDelay(), 5);
    saveScreenshot(window, QStringLiteral("phone-auto-follow-settings.png"));
    auto *snap = item("snapToRoadOption");
    QVERIFY(snap);
    const auto snapPoint = snap->mapToItem(optionsList, QPointF(0, snap->height() / 2));
    optionsList->setProperty("contentY",
                             optionsList->property("contentY").toReal() + snapPoint.y() - optionsList->height() / 2);
    QVERIFY(planner->snapToRoad());
    tap(snap);
    QTRY_VERIFY(!planner->snapToRoad());
    saveScreenshot(window, QStringLiteral("phone-snap-to-road.png"));
    auto *arrival = item("arrivalDistance");
    QVERIFY(arrival);
    const auto arrivalPoint = arrival->mapToItem(optionsList, QPointF(0, arrival->height() / 2));
    optionsList->setProperty("contentY",
                             optionsList->property("contentY").toReal() + arrivalPoint.y() - optionsList->height() / 2);
    tap(arrival);
    auto *arrivalPopup = qvariant_cast<QObject *>(arrival->property("popup"));
    QVERIFY(arrivalPopup);
    QTRY_VERIFY(arrivalPopup->property("opened").toBool());
    auto *arrivalChoices = qvariant_cast<QQuickItem *>(arrivalPopup->property("contentItem"));
    QTRY_VERIFY(sceneItem(arrivalChoices, QStringLiteral("arrivalDistance-2")));
    tap(sceneItem(arrivalChoices, QStringLiteral("arrivalDistance-2")));
    QTRY_COMPARE(planner->arrivalDistance(), RoutePlanner::ArrivalLate);
    saveScreenshot(window, QStringLiteral("phone-arrival-distance-settings.png"));
    auto *recalc = item("offRouteRecalculation");
    QVERIFY(recalc);
    const auto recalcPoint = recalc->mapToItem(optionsList, QPointF(0, recalc->height() / 2));
    optionsList->setProperty("contentY", optionsList->property("contentY").toReal() + recalcPoint.y() - optionsList->height() / 2);
    QTRY_VERIFY(recalc->isVisible());
    tap(recalc);
    QTRY_VERIFY(!planner->offRouteRecalculation());
    auto *reverse = item("wrongDirectionRecalculation");
    QVERIFY(reverse);
    const auto reversePoint = reverse->mapToItem(optionsList, QPointF(0, reverse->height() / 2));
    optionsList->setProperty("contentY", optionsList->property("contentY").toReal() + reversePoint.y() - optionsList->height() / 2);
    QTRY_VERIFY(reverse->isVisible());
    tap(reverse);
    QTRY_VERIFY(!planner->wrongDirectionRecalculation());
    tap(reverse);
    QTRY_VERIFY(planner->wrongDirectionRecalculation());
    const auto recalcPointAgain = recalc->mapToItem(optionsList, QPointF(0, recalc->height() / 2));
    optionsList->setProperty("contentY", optionsList->property("contentY").toReal() + recalcPointAgain.y() - optionsList->height() / 2);
    tap(recalc);
    QTRY_VERIFY(planner->offRouteRecalculation());
    auto *distance = item("routeRecalculationDistance");
    QVERIFY(distance);
    tap(distance);
    auto *distancePopup = qvariant_cast<QObject *>(distance->property("popup"));
    QVERIFY(distancePopup);
    QTRY_VERIFY(distancePopup->property("opened").toBool());
    auto *distanceChoices = qvariant_cast<QQuickItem *>(distancePopup->property("contentItem"));
    QTRY_VERIFY(sceneItem(distanceChoices, QStringLiteral("routeRecalculationDistance-4")));
    tap(sceneItem(distanceChoices, QStringLiteral("routeRecalculationDistance-4")));
    QTRY_COMPARE(planner->routeRecalculationDistance(), 50.0);
    saveScreenshot(window, QStringLiteral("phone-route-recalculation.png"));
    settings.setValue(QStringLiteral("navigation/autoZoom/bicycle"), QStringLiteral("invalid"));
    RoutePlanner restored;
    restored.setSettings(settings);
    QCOMPARE(restored.voiceProvider(), QStringLiteral("test-engine"));
    QVERIFY(!restored.voiceMuted());
    QVERIFY(!restored.speakStreetNames());
    QVERIFY(!restored.snapToRoad());
    QCOMPARE(restored.arrivalDistance(), RoutePlanner::ArrivalLate);
    QCOMPARE(restored.autoZoomScale(), RoutePlanner::ZoomClose);
    QCOMPARE(restored.autoFollowDelay(), 5);
    restored.setProfile(QStringLiteral("bicycle"));
    QCOMPARE(restored.voiceProvider(), QStringLiteral("auto"));
    QVERIFY(restored.speakStreetNames());
    QVERIFY(restored.snapToRoad());
    QCOMPARE(restored.autoZoomScale(), RoutePlanner::ZoomOff);
    restored.setProfile(QStringLiteral("truck"));
    QCOMPARE(restored.autoZoomScale(), RoutePlanner::ZoomFar);
}

void LocationTest::autoFollowAfterManualMovement()
{
    QTemporaryDir directory;
    QSettings settings(directory.filePath(QStringLiteral("follow.ini")), QSettings::IniFormat);
    auto *source = new TestPositionSource;
    MapLocation location(source);
    MapView map;
    map.setLocation(&location);
    auto *planner = map.routePlanner();
    planner->setSettings(settings);
    QCOMPARE(planner->autoFollowDelay(), 15);
    planner->setProfile(QStringLiteral("bicycle"));
    QCOMPARE(planner->autoFollowDelay(), 15);
    planner->setProfile(QStringLiteral("pedestrian"));
    QCOMPARE(planner->autoFollowDelay(), 0);
    planner->setProfile(QStringLiteral("truck"));
    QCOMPARE(planner->autoFollowDelay(), 15);
    planner->setProfile(QStringLiteral("car"));
    planner->setAutoFollowProfile(QStringLiteral("custom-car"));
    planner->setAutoFollowDelay(5);
    planner->setAutoFollowDelay(7);
    QCOMPARE(planner->autoFollowDelay(), 5);
    planner->setAutoFollowProfile(QStringLiteral("other-car"));
    QCOMPARE(planner->autoFollowDelay(), 15);
    planner->setAutoFollowProfile(QStringLiteral("custom-car"));
    RoutePlanner restored;
    restored.setSettings(settings);
    restored.setAutoFollowProfile(QStringLiteral("custom-car"));
    QCOMPARE(restored.autoFollowDelay(), 5);

    auto *timer = map.findChild<QTimer *>(QStringLiteral("autoFollowTimer"));
    QVERIFY(timer);
    location.recenter();
    map.beginGesture({100, 100});
    map.endGesture();
    QVERIFY(!timer->isActive()); // Browsing, not navigating.
    const QUrl fixture = QUrl::fromLocalFile(QStringLiteral(OSMLIN_TEST_MAP));
    planner->setMaps({fixture});
    planner->begin();
    planner->choosePoint({24.159547, 56.92607});
    planner->choosePoint({24.169659, 56.923128});
    QTRY_COMPARE_WITH_TIMEOUT(planner->state(), RoutePlanner::Ready, 15000);
    planner->startGuidance();
    QVERIFY(location.following());
    map.beginGesture({100, 100});
    QVERIFY(timer->isActive());
    QCOMPARE(timer->interval(), 5000);
    map.moveGesture({110, 110});
    map.endGesture();
    QVERIFY(QMetaObject::invokeMethod(timer, "timeout", Qt::DirectConnection));
    QVERIFY(location.following());
    map.beginGesture({100, 100});
    map.endGesture();
    planner->stopGuidance();
    QVERIFY(!timer->isActive());
    QVERIFY(QMetaObject::invokeMethod(timer, "timeout", Qt::DirectConnection));
    QVERIFY(!location.following());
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
        const auto tap = [window, touch](QQuickItem *control) {
            const auto point = sceneCenter(control);
            QTest::touchEvent(window, touch).press(0, point, window);
            QTest::touchEvent(window, touch).release(0, point, window);
        };
        auto *action = window->findChild<QObject *>(QStringLiteral("profilesAction"));
        QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
        QTRY_VERIFY(item("profileMapOrientationMobile") && item("profileMapOrientationMobile")->isVisible());
        QVERIFY(item("profileMapOrientation") && !item("profileMapOrientation")->isVisible());
        waitForLayers(window);
        tap(item("profileMapOrientationMobile"));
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
        tap(sceneItem(choices, QStringLiteral("profileOrientationChoice-3")));
        QTRY_VERIFY(!sheet->property("opened").toBool());
        QTRY_COMPARE(map->orientation(), MapView::ManualRotation);
        QTRY_COMPARE(map->azimuth(), 0);
        saveScreenshot(window, QStringLiteral("phone-profile-orientation.png"));
        QVERIFY(QMetaObject::invokeMethod(item("profilesPage"), "closeRequested"));
        waitForLayers(window);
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

void LocationTest::showsLiveLocationWidgets()
{
    const QByteArray type(QCompass::sensorType);
    const QByteArray identifier("osmlin-test-relative-bearing");
    const auto previousDefault = QSensor::defaultSensorForType(type);
    TestCompassFactory factory;
    QSensorManager::registerBackend(type, identifier, &factory);
    QSensorManager::setDefaultBackend(type, identifier);
    const auto cleanup = qScopeGuard([&] {
        QSensorManager::setDefaultBackend(type, previousDefault);
        QSensorManager::unregisterBackend(type, identifier);
    });
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("widgets.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    profiles.setSpeedUnit(UnitFormatter::KilometersPerHour);
    profiles.setAltitudeUnit(UnitFormatter::Meters);
    MapMarkers markers(directory.filePath(QStringLiteral("markers.json")));
    const QPointF origin(24.16, 56.93);
    auto *source = new TestPositionSource;
    MapLocation location(source);
    const QSignalSpy speedChanges(&location, &MapLocation::displaySpeedChanged);
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                 {QStringLiteral("profiles"), QVariant::fromValue(&profiles)},
                                 {QStringLiteral("markers"), QVariant::fromValue(&markers)},
                                 {QStringLiteral("location"), QVariant::fromValue(&location)}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window && QTest::qWaitForWindowActive(window));
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    QVERIFY(!factory.backend);
    const QList<QUrl> maps{QUrl::fromLocalFile(QStringLiteral(OSMLIN_TEST_MAP))};
    map->restoreMaps(maps, origin, 16);
    QTRY_VERIFY(map->mapAvailable());
    auto *profilesAction = window->findChild<QObject *>(QStringLiteral("profilesAction"));
    QVERIFY(profilesAction && QMetaObject::invokeMethod(profilesAction, "trigger"));
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    auto *touch = QTest::createTouchDevice();
    const auto tap = [window, touch, &item](const char *name) {
        auto *control = item(name);
        QVERIFY2(control && control->isVisible(), name);
        const auto center = sceneCenter(control);
        QTest::touchEvent(window, touch).press(0, center, window);
        QTest::touchEvent(window, touch).release(0, center, window);
    };
    QTRY_VERIFY(item("configureMapWidgets"));
    waitForLayers(window);
    tap("configureMapWidgets");
    QTRY_VERIFY(item("showWidget-altitude"));
    waitForLayers(window);
    QVERIFY(!item("showWidget-altitude")->property("checked").toBool());
    tap("showWidget-altitude");
    QTRY_VERIFY(item("showWidget-altitude")->property("checked").toBool());
    tap("showWidget-trueBearing");
    QTRY_VERIFY(item("showWidget-trueBearing")->property("checked").toBool());
    tap("showWidget-magnetic_bearing");
    QTRY_VERIFY(item("showWidget-magnetic_bearing")->property("checked").toBool());
    tap("showWidget-relative_bearing");
    QTRY_VERIFY(item("showWidget-relative_bearing")->property("checked").toBool());
    QVERIFY(map->relativeBearingEnabled());
    QVERIFY(factory.backend);
    QCOMPARE(factory.backend->starts, 1);
    tap("widgetPlacement-trueBearing");
    auto *placementDialog = window->findChild<QObject *>(QStringLiteral("widgetPlacementDialog"));
    QVERIFY(placementDialog);
    QTRY_VERIFY(placementDialog->property("opened").toBool());
    auto *placementChoice = item("widgetPlacementChoice");
    QVERIFY(placementChoice);
    tap("widgetPlacementChoice");
    QTRY_VERIFY(item("widgetPlacementOption-left") && item("widgetPlacementOption-left")->isVisible());
    tap("widgetPlacementOption-left");
    QTRY_COMPARE(placementChoice->property("currentValue").toString(), QStringLiteral("left"));
    tap("widgetPlacementConfirm");
    QTRY_VERIFY(!placementDialog->property("opened").toBool());
    QVERIFY(profiles.setWidgetPlacement(QStringLiteral("plain_time"), QStringLiteral("left")));
    QVERIFY(profiles.setWidgetVisible(QStringLiteral("plain_time"), true));
    const auto leftIds = [&profiles](const QString &layout) {
        QStringList ids;
        for (const auto &entry : profiles.widgetsForLayout(layout)) {
            const auto widget = entry.toMap();
            if (widget.value(QStringLiteral("placement")) == QLatin1String("left"))
                ids.append(widget.value(QStringLiteral("id")).toString());
        }
        return ids;
    };
    const auto landscape = leftIds(QStringLiteral("landscape"));
    QVERIFY(profiles.moveWidgetInPanel(QStringLiteral("plain_time"), -1, QStringLiteral("portrait")));
    const auto portrait = leftIds(QStringLiteral("portrait"));
    QVERIFY(portrait.indexOf(QStringLiteral("plain_time")) < portrait.indexOf(QStringLiteral("trueBearing")));
    QVERIFY(landscape.indexOf(QStringLiteral("plain_time")) > landscape.indexOf(QStringLiteral("trueBearing")));
    QCOMPARE(leftIds(QStringLiteral("landscape")), landscape);
    QVERIFY(QMetaObject::invokeMethod(item("widgetsPage"), "closeRequested"));
    waitForLayers(window);
    QVERIFY(QMetaObject::invokeMethod(item("profilesPage"), "closeRequested"));
    waitForLayers(window);
    tap("myLocation");
    QTRY_COMPARE(source->starts, 1);
    source->report(origin, 100);
    QTRY_VERIFY(item("mapWidget-altitude") && item("mapWidget-altitude")->isVisible());
    QCOMPARE(item("mapWidget-altitude")->property("text").toString(), QStringLiteral("35 m"));
    QVERIFY(item("mapWidget-speed")->property("text").toString().startsWith(QStringLiteral("9")));
    QCOMPARE(speedChanges.size(), 1);
    source->report(origin, 101, 20, -1, 2.507);
    QCOMPARE(speedChanges.size(), 1);
    source->report(origin, 102, 20, -1, 2.52);
    QCOMPARE(speedChanges.size(), 2);
    QVERIFY(!item("mapWidget-trueBearing")->isVisible());
    QVERIFY(!item("mapWidget-magnetic_bearing")->isVisible());
    QVERIFY(markers.add(QStringLiteral("North"), origin + QPointF(0, 0.01)));
    QTRY_COMPARE(item("mapWidget-trueBearing")->property("text").toString(), QStringLiteral("0°"));
    QTRY_VERIFY(item("mapWidget-magnetic_bearing")->isVisible());
    const auto expectedMagnetic = [&](const QPointF &target) {
        const double value = location.magneticBearing(QGeoCoordinate(origin.y(), origin.x()),
            QGeoCoordinate(target.y(), target.x()), QDateTime::currentMSecsSinceEpoch());
        return UnitFormatter::azimuth(value, profiles.angleUnit()) + QStringLiteral(" M");
    };
    QTRY_COMPARE(item("mapWidget-magnetic_bearing")->property("text").toString(),
                 expectedMagnetic(origin + QPointF(0, 0.01)));
    QVERIFY(!item("mapWidget-relative_bearing")->isVisible());
    const auto target = QGeoCoordinate(origin.y() + 0.01, origin.x());
    const auto now = QDateTime::currentMSecsSinceEpoch();
    const auto nan = std::numeric_limits<double>::quiet_NaN();
    map->setOrientation(MapView::NorthUp);
    factory.backend->report(0);
    QTRY_VERIFY(item("mapWidget-relative_bearing")->isVisible());
    QCOMPARE(item("mapWidget-relative_bearing")->property("text").toString(),
             UnitFormatter::azimuth(location.relativeBearing(target, 0, now), profiles.angleUnit()));
    const auto compassValue = location.relativeBearing(target, 0, now);
    const auto west = QGeoCoordinate(origin.y(), origin.x() - 0.01);
    const auto westRelative = location.relativeBearing(west, 359, now);
    QVERIFY(westRelative >= -180 && westRelative <= 180);
    QVERIFY(westRelative < 0);
    source->report(origin, 103, 20, 90, 0.5);
    QCOMPARE(location.relativeBearing(target, 0, now), compassValue);
    source->report(origin, 104, 20, 90, 1.0);
    QVERIFY(location.relativeBearing(target, 0, now) != compassValue);
    QTRY_COMPARE(item("mapWidget-relative_bearing")->property("text").toString(),
                 UnitFormatter::azimuth(location.relativeBearing(target, 0, now), profiles.angleUnit()));
    QCOMPARE(location.relativeBearing(target, nan, now), location.relativeBearing(target, 0, now));
    source->report(origin, 105, 20, -1, 3.0);
    QCOMPARE(location.relativeBearing(target, 0, now), compassValue);
    QTRY_COMPARE(item("mapWidget-relative_bearing")->property("text").toString(),
                 UnitFormatter::azimuth(compassValue, profiles.angleUnit()));
    QVERIFY(std::isnan(location.relativeBearing(target, nan, now)));
    QVERIFY(profiles.setWidgetVisible(QStringLiteral("relative_bearing"), false));
    QCOMPARE(factory.backend->stops, 1);
    QVERIFY(std::isnan(map->compassHeading()));
    QVERIFY(profiles.setWidgetVisible(QStringLiteral("relative_bearing"), true));
    QTRY_COMPARE(factory.backend->starts, 2);
    QTRY_VERIFY(!item("mapWidget-relative_bearing")->isVisible());
    QCOMPARE(location.magneticBearing(QGeoCoordinate(0, -1), QGeoCoordinate(0, 0), 1577836800000LL), 94.0);
    QVERIFY(std::isnan(location.magneticBearing(QGeoCoordinate(), QGeoCoordinate(0, 0), 1577836800000LL)));
    auto *bearingAccessible = QAccessible::queryAccessibleInterface(item("mapWidget-trueBearing"));
    QVERIFY(bearingAccessible);
    QCOMPARE(bearingAccessible->text(QAccessible::Name), QStringLiteral("True bearing: 0°"));
    QVERIFY(item("mapWidget-trueBearing")->mapToScene(QPointF()).x() < window->width() / 2);
    QTRY_VERIFY(item("mapWidget-plain_time") && item("mapWidget-plain_time")->isVisible());
    QTRY_VERIFY(item("mapWidget-plain_time")->mapToScene(QPointF()).y()
                < item("mapWidget-trueBearing")->mapToScene(QPointF()).y());
    auto *compass = item("mapCompass");
    QVERIFY(compass && compass->isVisible());
    QTRY_VERIFY(item("mapWidget-plain_time")->mapToScene(QPointF()).y()
                >= compass->mapToScene(QPointF()).y() + compass->height());
    profiles.setAngleUnit(UnitFormatter::Mils);
    const auto stop = origin + QPointF(0, -0.01);
    QVERIFY(map->routePlanner()->beginThrough({origin, stop, origin + QPointF(0, 0.02)}));
    QTRY_COMPARE(item("mapWidget-trueBearing")->property("text").toString(), QStringLiteral("3200 mil"));
    QTRY_COMPARE(item("mapWidget-magnetic_bearing")->property("text").toString(), expectedMagnetic(stop));
    QTRY_COMPARE(bearingAccessible->text(QAccessible::Name), QStringLiteral("True bearing: 3200 mil"));
    profiles.setAltitudeUnit(UnitFormatter::Feet);
    QTRY_COMPARE(item("mapWidget-altitude")->property("text").toString(), QStringLiteral("115 ft"));
    map->routePlanner()->clear();
    QTRY_COMPARE(item("mapWidget-magnetic_bearing")->property("text").toString(),
                 expectedMagnetic(origin + QPointF(0, 0.01)));
    const auto eastMarker = origin + QPointF(0.01, 0);
    QVERIFY(markers.add(QStringLiteral("East"), eastMarker));
    QTRY_COMPARE(item("mapWidget-trueBearing")->property("text").toString(), QStringLiteral("1582 mil"));
    QTRY_COMPARE(item("mapWidget-magnetic_bearing")->property("text").toString(), expectedMagnetic(eastMarker));
    QVERIFY(markers.setPassed(0, true));
    QTRY_COMPARE(item("mapWidget-trueBearing")->property("text").toString(), QStringLiteral("0 mil"));
    QTRY_COMPARE(item("mapWidget-magnetic_bearing")->property("text").toString(),
                 expectedMagnetic(origin + QPointF(0, 0.01)));
    saveScreenshot(window, QStringLiteral("phone-location-widgets.png"));
    source->report(origin, 106, 20, -1, -1, std::numeric_limits<double>::quiet_NaN());
    QTRY_VERIFY(!item("mapWidget-speed")->isVisible() && !item("mapWidget-altitude")->isVisible());
    QVERIFY(markers.setPassed(0, true));
    QTRY_VERIFY(!item("mapWidget-trueBearing")->isVisible());
    QTRY_VERIFY(!item("mapWidget-magnetic_bearing")->isVisible());
    profiles.setActive(QStringLiteral("car"));
    QTRY_VERIFY(!item("mapWidget-altitude"));
    QCOMPARE(profiles.angleUnit(), UnitFormatter::SignedDegrees);
    profiles.setActive(QStringLiteral("default"));
    QTRY_VERIFY(item("mapWidget-altitude"));
    QCOMPARE(profiles.angleUnit(), UnitFormatter::Mils);
    ApplicationProfiles reopened(settings);
    QCOMPARE(reopened.widgets(), profiles.widgets());
    QCOMPARE(reopened.widgetsForLayout(QStringLiteral("landscape")), profiles.widgetsForLayout(QStringLiteral("landscape")));
    reopened.resetWidgets();
    const auto widgets = reopened.widgets();
    QVERIFY(std::none_of(widgets.cbegin(), widgets.cend(), [](const QVariant &entry) {
        const auto widget = entry.toMap();
        return widget.value(QStringLiteral("panel")) == QStringLiteral("location")
            && widget.value(QStringLiteral("enabled")).toBool();
    }));
}

void LocationTest::showsCoordinateWidgetsWithTouch()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("widgets.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    const QString centerId = QStringLiteral("coordinates_map_center");
    const QString currentId = QStringLiteral("coordinates_current_location");
    const QString ddd = QStringLiteral("builtin:ddd");
    const QString dms = QStringLiteral("builtin:dms");
    QVERIFY(!profiles.setWidgetCoordinateFormat(QStringLiteral("altitude"), dms));
    QVERIFY(!profiles.setWidgetCoordinateFormat(centerId, QStringLiteral("epsg:0")));

    auto *source = new TestPositionSource;
    MapLocation location(source);
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                 {QStringLiteral("profiles"), QVariant::fromValue(&profiles)},
                                 {QStringLiteral("location"), QVariant::fromValue(&location)}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window && QTest::qWaitForWindowExposed(window));
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    const QPointF focus(24.159547, 56.92607);
    map->restoreMaps({QUrl::fromLocalFile(QStringLiteral(OSMLIN_TEST_MAP))}, focus, 16);
    QTRY_VERIFY(map->mapAvailable());
    QTRY_COMPARE(map->zoom(), 16);
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    auto *touch = QTest::createTouchDevice();
    const auto tap = [&](const char *name) {
        auto *control = item(name);
        QVERIFY(control && control->isVisible() && control->isEnabled());
        revealControl(control);
        QTest::qWait(500);
        control = item(name);
        QVERIFY(control && control->isVisible() && control->isEnabled());
        revealControl(control);
        QTest::qWait(100);
        const auto point = sceneCenter(control);
        qInfo() << "coordinate widget touch" << name << point << window->size();
        QVERIFY(QRect(QPoint(), window->size()).contains(point));
        QTest::touchEvent(window, touch).press(0, point, window);
        QTest::touchEvent(window, touch).release(0, point, window);
    };
    auto *profilesAction = window->findChild<QObject *>(QStringLiteral("profilesAction"));
    QVERIFY(profilesAction && QMetaObject::invokeMethod(profilesAction, "trigger"));
    waitForLayers(window);
    tap("configureMapWidgets");
    waitForLayers(window);
    QTRY_VERIFY(item("showWidget-coordinates_current_location"));
    tap("showWidget-coordinates_map_center");
    QTRY_VERIFY(item("showWidget-coordinates_map_center")
                && item("showWidget-coordinates_map_center")->property("checked").toBool());
    tap("showWidget-coordinates_current_location");
    QTRY_VERIFY(item("showWidget-coordinates_current_location")
                && item("showWidget-coordinates_current_location")->property("checked").toBool());
    tap("widgetFormat-coordinates_map_center");
    QTRY_VERIFY(item("widgetCoordinateFormatChoice"));
    tap("widgetCoordinateFormatChoice");
    QTRY_VERIFY(item("widgetCoordinateFormat-builtin:dms"));
    tap("widgetCoordinateFormat-builtin:dms");
    tap("applyWidgetCoordinateFormat");
    QVERIFY(QMetaObject::invokeMethod(item("widgetsPage"), "closeRequested"));
    waitForLayers(window);
    QVERIFY(QMetaObject::invokeMethod(item("profilesPage"), "closeRequested"));
    waitForLayers(window);
    QCOMPARE(source->starts, 1);

    const auto centerText = CoordinateFormats::format(dms, map->center());
    const auto widgetText = [&](const char *name) {
        auto *button = item(name);
        return button && button->isVisible() ? button->property("text").toString() : QString();
    };
    QTRY_COMPARE(widgetText("mapWidget-coordinates_map_center"), centerText);
    QTRY_COMPARE(widgetText("mapWidget-coordinates_current_location"), QStringLiteral("Searching for GPS…"));
    QVERIFY(!item("mapWidget-coordinates_current_location")->isEnabled());
    const QPointF fix(24.171577, 56.92507);
    source->report(fix, 120);
    const auto currentText = CoordinateFormats::format(ddd, fix);
    QTRY_COMPARE(widgetText("mapWidget-coordinates_current_location"), currentText);
    saveScreenshot(window, QStringLiteral("phone-coordinate-widgets.png"));
    tap("mapWidget-coordinates_map_center");
    QTRY_COMPARE(QGuiApplication::clipboard()->text(), centerText);
    tap("mapWidget-coordinates_current_location");
    QTRY_COMPARE(QGuiApplication::clipboard()->text(), currentText);

    ApplicationProfiles reopened(settings);
    QCOMPARE(reopened.widgets(), profiles.widgets());
    profiles.setActive(QStringLiteral("bicycle"));
    QTRY_VERIFY(widgetText("mapWidget-coordinates_map_center").isEmpty());
    profiles.setActive(QStringLiteral("default"));
    QTRY_COMPARE(widgetText("mapWidget-coordinates_map_center"), centerText);
    profiles.resetWidgets();
    QVERIFY(profiles.setWidgetVisible(centerId, true));
    QVERIFY(profiles.setWidgetVisible(currentId, true));
    QTRY_COMPARE(widgetText("mapWidget-coordinates_map_center"), CoordinateFormats::format(ddd, map->center()));
    QCOMPARE(source->starts, 1);
}
