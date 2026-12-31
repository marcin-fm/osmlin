#include <OsmAndCore/QtExtensions.h>

#include "LocationTest.h"
#include "mapview/CheckedTouch.h"
#include "mapview/FramePresentation.h"
#include "mapview/TestSupport.h"
#include "mapview/location/TestPositionSource.h"
#include "map/MapView.h"
#include "places/MapMarkers.h"
#include "location/MapLocation.h"
#include "settings/ApplicationProfiles.h"
#include "search/CoordinateFormats.h"

#include <QAccessible>
#include <QClipboard>
#include <QGuiApplication>
#include <QPointer>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQmlExpression>
#include <QQuickWindow>
#include <QScopeGuard>
#include <QSensorBackend>
#include <QSensorManager>
#include <QSettings>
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
    void loseSensor() { sensorStopped(); }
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

template<typename Item>
void enableWidget(QQuickWindow *window, QPointingDevice *touch, const Item &item, const char *name)
{
    QPointer<QQuickItem> target;
    QRectF bounds;
    const auto ready = [&] {
        target = item(name);
        if (!target)
            return false;
        revealControl(target);
        if (!waitForFramePresentation(window) || !target || target != item(name))
            return false;
        bounds = target->mapRectToScene(target->boundingRect());
        QPointF center;
        return waitForFramePresentation(window) && target && target == item(name)
            && target->mapRectToScene(target->boundingRect()) == bounds
            && CheckedTouch::centerVisibleThroughClips(target, center);
    };
    QVERIFY(QTest::qWaitFor(ready));
    QVERIFY(!target->property("checked").toBool());
    QSignalSpy toggled(target.data(), SIGNAL(toggled()));
    QVERIFY(toggled.isValid());
    qInfo() << "widget touch" << name << target.data() << bounds;
    QVERIFY(CheckedTouch::tapControl(window, touch, target));
    QTRY_COMPARE(toggled.count(), 1);
    QTRY_VERIFY(item(name) && item(name)->property("checked").toBool());
}

template<typename Item, typename Tap>
void placeBearingOnLeft(QQuickWindow *window, const Item &item, const Tap &tap)
{
    QVERIFY(tap("widgetPlacement-trueBearing"));
    auto *placementDialog = window->findChild<QObject *>(QStringLiteral("widgetPlacementDialog"));
    QVERIFY(placementDialog);
    QTRY_VERIFY(placementDialog->property("opened").toBool());
    auto *placementChoice = item("widgetPlacementChoice");
    QVERIFY(placementChoice);
    QVERIFY(tap("widgetPlacementChoice"));
    QTRY_VERIFY(item("widgetPlacementOption-left") && item("widgetPlacementOption-left")->isVisible());
    QVERIFY(tap("widgetPlacementOption-left"));
    QTRY_COMPARE(placementChoice->property("currentValue").toString(), QStringLiteral("left"));
    auto *popup = qvariant_cast<QObject *>(placementChoice->property("popup"));
    QVERIFY(popup);
    QTRY_VERIFY(!popup->property("visible").toBool());
    auto *confirm = item("widgetPlacementConfirm");
    QVERIFY(confirm);
    QSignalSpy clicked(confirm, SIGNAL(clicked()));
    QVERIFY(tap("widgetPlacementConfirm"));
    QTRY_COMPARE(clicked.count(), 1);
    QTRY_VERIFY(!placementDialog->property("opened").toBool());
}

void verifyPortraitWidgetOrder(ApplicationProfiles &profiles)
{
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
    const auto timeId = QStringLiteral("plain_time");
    const auto bearingId = QStringLiteral("trueBearing");
    QVERIFY(portrait.contains(timeId) && portrait.contains(bearingId));
    QVERIFY(landscape.contains(timeId) && landscape.contains(bearingId));
    QVERIFY(portrait.indexOf(timeId) < portrait.indexOf(bearingId));
    QVERIFY(landscape.indexOf(timeId) > landscape.indexOf(bearingId));
    QCOMPARE(leftIds(QStringLiteral("landscape")), landscape);
}

template<typename Item>
void verifySpeedRounding(const Item &item, TestPositionSource *source, const QPointF &origin,
                         ApplicationProfiles &profiles, const QSignalSpy &speedChanges)
{
    QVERIFY(item("mapWidget-speed")->property("text").toString().startsWith(QStringLiteral("9")));
    QCOMPARE(speedChanges.size(), 1);
    source->report(origin, 101, 20, -1, 2.507);
    QCOMPARE(speedChanges.size(), 1);
    source->report(origin, 102, 20, -1, 2.52);
    QCOMPARE(speedChanges.size(), 2);
    profiles.setSpeedUnit(UnitFormatter::MilesPerHour);
    const auto visibleSpeedText = [&] {
        auto *speed = item("mapWidget-speed");
        return speed && speed->isVisible() ? speed->property("text").toString() : QString();
    };
    QTRY_COMPARE(visibleSpeedText(), QStringLiteral("6 mph"));
    profiles.setSpeedUnit(UnitFormatter::KilometersPerHour);
    QTRY_COMPARE(visibleSpeedText(), QStringLiteral("9 km/h"));
    QCOMPARE(speedChanges.size(), 2);
}

template<typename Item>
void verifyBearingSource(const Item &item, TestPositionSource *source, const QPointF &origin,
                         MapLocation &location, ApplicationProfiles &profiles, MapView *map,
                         TestCompassFactory &factory)
{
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
}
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
    map->setViewAngleVisibility(0);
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
        return CheckedTouch::tapControl(window, touch, item(name));
    };
    const auto layersReady = [window] {
        waitForLayers(window);
        return !QTest::currentTestFailed();
    };
    QTRY_VERIFY(item("configureMapWidgets"));
    QVERIFY(layersReady());
    QVERIFY(tap("configureMapWidgets"));
    QTRY_VERIFY(item("showWidget-altitude"));
    QVERIFY(layersReady());
    for (const auto *name : {"showWidget-altitude", "showWidget-trueBearing",
                             "showWidget-magnetic_bearing", "showWidget-relative_bearing"}) {
        enableWidget(window, touch, item, name);
        if (QTest::currentTestFailed())
            return;
    }
    QVERIFY(map->relativeBearingEnabled());
    QTRY_VERIFY(factory.backend);
    QTRY_COMPARE(factory.backend->starts, 1);
    placeBearingOnLeft(window, item, tap);
    if (QTest::currentTestFailed())
        return;
    verifyPortraitWidgetOrder(profiles);
    if (QTest::currentTestFailed())
        return;
    QVERIFY(QMetaObject::invokeMethod(item("widgetsPage"), "closeRequested"));
    QVERIFY(layersReady());
    QVERIFY(QMetaObject::invokeMethod(item("profilesPage"), "closeRequested"));
    QVERIFY(layersReady());
    QVERIFY(tap("myLocation"));
    QTRY_COMPARE(source->starts, 1);
    source->report(origin, 100);
    QTRY_VERIFY(item("mapWidget-altitude") && item("mapWidget-altitude")->isVisible());
    QCOMPARE(item("mapWidget-altitude")->property("text").toString(), QStringLiteral("35 m"));
    // Measurement suppresses device widgets but not the location panel.
    auto *measureAction = window->findChild<QObject *>(QStringLiteral("measureRouteAction"));
    QVERIFY(measureAction && QMetaObject::invokeMethod(measureAction, "trigger"));
    QTRY_VERIFY(window->property("measuring").toBool());
    QTRY_VERIFY(item("mapWidget-altitude") && item("mapWidget-altitude")->isVisible());
    QTRY_VERIFY(!item("mapWidget-plain_time") || !item("mapWidget-plain_time")->isVisible());
    QVERIFY(QMetaObject::invokeMethod(window, "stopMeasurement"));
    QTRY_VERIFY(!window->property("measuring").toBool());
    QTRY_VERIFY(item("mapWidget-plain_time") && item("mapWidget-plain_time")->isVisible());
    verifySpeedRounding(item, source, origin, profiles, speedChanges);
    if (QTest::currentTestFailed())
        return;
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
    verifyBearingSource(item, source, origin, location, profiles, map, factory);
    if (QTest::currentTestFailed())
        return;
    QVERIFY(profiles.setWidgetVisible(QStringLiteral("relative_bearing"), false));
    QVERIFY(!map->relativeBearingEnabled());
    QCOMPARE(factory.backend->stops, 1);
    QVERIFY(std::isnan(map->compassHeading()));
    QVERIFY(profiles.setWidgetVisible(QStringLiteral("relative_bearing"), true));
    QVERIFY(map->relativeBearingEnabled());
    QTRY_COMPARE(factory.backend->starts, 2);
    QTRY_VERIFY(!item("mapWidget-relative_bearing")->isVisible());
    QVERIFY(profiles.setWidgetVisible(QStringLiteral("max_speed"), true));
    QVERIFY(map->maximumSpeedWidgetEnabled());
    QVERIFY(profiles.setWidgetVisible(QStringLiteral("max_speed"), false));
    QVERIFY(!map->maximumSpeedWidgetEnabled());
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

void LocationTest::updatesViewAngleCompass()
{
    const QByteArray type(QCompass::sensorType);
    const QByteArray identifier("osmlin-test-view-angle");
    const auto previousDefault = QSensor::defaultSensorForType(type);
    TestCompassFactory factory;
    QSensorManager::registerBackend(type, identifier, &factory);
    QSensorManager::setDefaultBackend(type, identifier);
    const auto cleanup = qScopeGuard([&] {
        QSensorManager::setDefaultBackend(type, previousDefault);
        QSensorManager::unregisterBackend(type, identifier);
    });
    QQuickWindow window;
    MapView map(window.contentItem());
    map.setOrientation(MapView::NorthUp);
    MapLocation location(new TestPositionSource);
    map.setLocation(&location);
    QVERIFY(!factory.backend);
    location.beginSimulation();
    QGeoPositionInfo fix(QGeoCoordinate(1, 1), QDateTime::currentDateTimeUtc());
    location.setSimulatedFix(fix);
    QTRY_VERIFY(factory.backend);
    QTRY_COMPARE(factory.backend->starts, 1);
    factory.backend->report(90);
    QCOMPARE(map.compassHeading(), 90.0);
    QCOMPARE(map.orientation(), MapView::NorthUp);
    // Simulate over two minutes of state checks without another sensor reading.
    auto *stateTimer = map.findChild<QTimer *>(QStringLiteral("compassStateTimer"));
    QVERIFY(stateTimer && stateTimer->isActive());
    for (int i = 0; i < 25; ++i)
        QVERIFY(QMetaObject::invokeMethod(stateTimer, "timeout", Qt::DirectConnection));
    location.setSimulatedFix(QGeoPositionInfo(QGeoCoordinate(1, 1), QDateTime::currentDateTimeUtc()));
    QCOMPARE(map.compassHeading(), 90.0);
    factory.backend->report(-1);
    QVERIFY(std::isnan(map.compassHeading()));
    factory.backend->report(0);
    QCOMPARE(map.compassHeading(), 0.0);
    map.setViewAngleVisibility(0);
    QCOMPARE(factory.backend->stops, 1);
    QVERIFY(!stateTimer->isActive());
    QVERIFY(std::isnan(map.compassHeading()));
    map.setRelativeBearingEnabled(true);
    QTRY_COMPARE(factory.backend->starts, 2);
    map.setViewAngleVisibility(1);
    map.setRelativeBearingEnabled(false);
    QCOMPARE(factory.backend->stops, 1);
    map.setVisible(false);
    QCOMPARE(factory.backend->stops, 2);
    QVERIFY(std::isnan(map.compassHeading()));
    map.setVisible(true);
    QTRY_COMPARE(factory.backend->starts, 3);
    QVERIFY(std::isnan(map.compassHeading()));
    factory.backend->report(180);
    QCOMPARE(map.compassHeading(), 180.0);
    factory.backend->loseSensor();
    QVERIFY(QMetaObject::invokeMethod(stateTimer, "timeout", Qt::DirectConnection));
    QVERIFY(std::isnan(map.compassHeading()));
    QTRY_COMPARE(factory.backend->starts, 4);
    QVERIFY(std::isnan(map.compassHeading()));
    factory.backend->report(270);
    QCOMPARE(map.compassHeading(), 270.0);
    location.endSimulation();
}

void LocationTest::rendersViewAngleCompass()
{
    const QByteArray type(QCompass::sensorType);
    const QByteArray identifier("osmlin-test-view-angle-render");
    const auto previousDefault = QSensor::defaultSensorForType(type);
    TestCompassFactory factory;
    QSensorManager::registerBackend(type, identifier, &factory);
    QSensorManager::setDefaultBackend(type, identifier);
    const auto cleanup = qScopeGuard([&] {
        QSensorManager::setDefaultBackend(type, previousDefault);
        QSensorManager::unregisterBackend(type, identifier);
    });
    QTemporaryDir directory;
    QSettings settings(directory.filePath(QStringLiteral("angle.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    MapLocation location(new TestPositionSource);
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                 {QStringLiteral("profiles"), QVariant::fromValue(&profiles)},
                                 {QStringLiteral("location"), QVariant::fromValue(&location)}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window && QTest::qWaitForWindowActive(window));
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    const QPointF origin(24.16, 56.93);
    map->restoreMaps({QUrl::fromLocalFile(QStringLiteral(OSMLIN_TEST_MAP))}, origin, 16);
    QTRY_VERIFY(map->mapAvailable());
    location.beginSimulation();
    QGeoPositionInfo fix(QGeoCoordinate(origin.y(), origin.x()), QDateTime::currentDateTimeUtc());
    fix.setAttribute(QGeoPositionInfo::HorizontalAccuracy, 20);
    location.setSimulatedFix(fix);
    QTRY_VERIFY(factory.backend);
    QTRY_COMPARE(factory.backend->starts, 1);
    for (const auto palette : {MapView::Day, MapView::Night}) {
        map->setPalette(palette);
        const auto suffix = palette == MapView::Day ? QStringLiteral("day") : QStringLiteral("night");
        map->restoreOrientation(MapView::NorthUp, 0, 0);
        factory.backend->report(0);
        QVERIFY(waitForFramePresentation(window));
        QTest::qWait(500);
        saveScreenshot(window, QStringLiteral("angle-north-") + suffix + QStringLiteral(".png"));
        factory.backend->report(90);
        QVERIFY(waitForFramePresentation(window));
        QTest::qWait(500);
        saveScreenshot(window, QStringLiteral("angle-east-") + suffix + QStringLiteral(".png"));
        factory.backend->report(-1);
        QVERIFY(std::isnan(map->compassHeading()));
        QVERIFY(waitForFramePresentation(window));
        QTest::qWait(500);
        saveScreenshot(window, QStringLiteral("angle-unknown-") + suffix + QStringLiteral(".png"));
        factory.backend->report(90);
        QCOMPARE(map->compassHeading(), 90.0);
        QVERIFY(waitForFramePresentation(window));
        QTest::qWait(500);
        saveScreenshot(window, QStringLiteral("angle-restored-") + suffix + QStringLiteral(".png"));
        map->restoreOrientation(MapView::ManualRotation, 90, 90);
        QTRY_VERIFY(qAbs(map->azimuth() - 90) < 1);
        QVERIFY(waitForFramePresentation(window));
        QTest::qWait(500);
        saveScreenshot(window, QStringLiteral("angle-rotated-") + suffix + QStringLiteral(".png"));
    }
}

void LocationTest::hudStatusAndOverlapTouch_data()
{
    QTest::addColumn<bool>("compact");
    QTest::newRow("compact") << true;
    QTest::newRow("desktop") << false;
}

template<typename Item, typename Tap>
static void checkOverlappingMapControls(MapView *map, ApplicationProfiles &profiles,
                                        QQuickItem *ruler, bool compact, const Item &item, const Tap &tap)
{
    auto *compass = item("mapCompass");
    QVERIFY(compass && compass->isVisible());
    auto *zoomPanel = item("mapZoomPanel");
    auto *zoomIn = item("mapZoomIn");
    QVERIFY(zoomPanel && zoomIn && zoomIn->isVisible());
    QQmlExpression clearRight(qmlContext(zoomPanel), zoomPanel, QStringLiteral("anchors.right = undefined"));
    clearRight.evaluate();
    QVERIFY2(!clearRight.hasError(), qPrintable(clearRight.error().toString()));
    auto *page = item("mainMapPage");
    QVERIFY(page);
    QCOMPARE(page->property("compactMapChrome").toBool(), compact);
    if (compact) {
        const auto compassPosition = compass->position();
        compass->setPosition(compass->parentItem()->mapFromScene(ruler->mapToScene(QPointF())));
        QVERIFY(ruler->contains(ruler->mapFromScene(sceneCenter(compass))));
        map->setOrientation(MapView::ManualRotation);
        QSignalSpy rotationReset(map, &MapView::orientationChanged);
        QVERIFY(tap(compass));
        QTRY_COMPARE(rotationReset.count(), 1);
        QCOMPARE(map->orientation(), MapView::ManualRotation);
        QCOMPARE(profiles.radiusRulerMode(), 1);
        compass->setPosition(compassPosition);
    } else {
        const auto compassOffset = compass->mapToItem(zoomPanel, QPointF());
        zoomPanel->setPosition(zoomPanel->parentItem()->mapFromScene(ruler->mapToScene(QPointF())) - compassOffset);
        QTRY_VERIFY(ruler->contains(ruler->mapFromScene(sceneCenter(compass))));
        map->setOrientation(MapView::ManualRotation);
        QSignalSpy rotationReset(map, &MapView::orientationChanged);
        QVERIFY(tap(compass));
        QTRY_COMPARE(profiles.radiusRulerMode(), 2);
        QCOMPARE(rotationReset.count(), 0);
    }
    const auto offset = zoomIn->mapToItem(zoomPanel, QPointF());
    zoomPanel->setPosition(zoomPanel->parentItem()->mapFromScene(ruler->mapToScene(QPointF())) - offset);
    QTRY_VERIFY(ruler->contains(ruler->mapFromScene(sceneCenter(zoomIn))));
    const auto oldZoom = map->zoom();
    QVERIFY(tap(zoomIn));
    QTRY_COMPARE(profiles.radiusRulerMode(), compact ? 2 : 0);
    QCOMPARE(map->zoom(), oldZoom);
}

template<typename Tap>
static void checkStatusWidgetTaps(QQuickItem *coordinate, QQuickItem *status, QQuickItem *ruler,
                                  ApplicationProfiles &profiles, const Tap &tap)
{
    QTRY_VERIFY(coordinate->mapToScene(QPointF()).y()
                >= status->mapToScene(QPointF(0, status->height())).y());
    QGuiApplication::clipboard()->clear();
    QVERIFY(tap(coordinate));
    QTRY_COMPARE(QGuiApplication::clipboard()->text(), coordinate->property("text").toString());
    QVERIFY(status->isVisible());
    QVERIFY(tap(ruler));
    QTRY_COMPARE(profiles.radiusRulerMode(), 1);
    QVERIFY(status->isVisible());
}

void LocationTest::hudStatusAndOverlapTouch()
{
    QFETCH(bool, compact);
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("hud.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    QVERIFY(profiles.setWidgetVisible(QStringLiteral("coordinates_map_center"), true));
    QVERIFY(profiles.setWidgetVisible(QStringLiteral("radius_ruler"), true));
    auto *source = new TestPositionSource;
    MapLocation location(source);
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("width"), compact ? 390 : 1280},
                                 {QStringLiteral("height"), compact ? 720 : 800},
                                 {QStringLiteral("profiles"), QVariant::fromValue(&profiles)},
                                 {QStringLiteral("location"), QVariant::fromValue(&location)}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window && QTest::qWaitForWindowExposed(window));
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    map->restoreMaps({QUrl::fromLocalFile(QStringLiteral(OSMLIN_TEST_MAP))}, {24.159547, 56.92607}, 16);
    QTRY_VERIFY(map->mapAvailable());
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    auto *touch = QTest::createTouchDevice();
    const auto tap = [&](QQuickItem *control) {
        return control && control->isVisible() && CheckedTouch::tapControl(window, touch, control);
    };
    auto *status = item("mapStatusMessage");
    auto *coordinate = item("mapWidget-coordinates_map_center");
    auto *ruler = item("mapWidget-radius_ruler");
    QTRY_VERIFY(status && status->isVisible() && coordinate && coordinate->isVisible()
                && ruler && ruler->isVisible());
    auto *articleReturn = item("returnToTravelArticle");
    auto *articleWorkflow = window->findChild<QObject *>(QStringLiteral("articleReturnWorkflow"));
    auto *topActions = item("compactMapTopActions");
    auto *compass = item("mapCompass");
    QVERIFY(articleReturn && articleWorkflow && topActions && compass);
    QQmlExpression spacingExpression(qmlContext(articleReturn), articleReturn,
                                    QStringLiteral("Kirigami.Units.largeSpacing"));
    const auto largeSpacing = spacingExpression.evaluate().toInt();
    QVERIFY2(!spacingExpression.hasError(), qPrintable(spacingExpression.error().toString()));
    QVERIFY(largeSpacing > 0);
    QVERIFY(articleWorkflow->setProperty("travelContext", QVariant::fromValue(QVariantMap{})));
    QTRY_VERIFY(articleReturn->isVisible());
    const auto expectedReturnY = [&] {
        qreal bottom = 0;
        for (auto *obstacle : {status, topActions, compact ? compass : nullptr}) {
            if (obstacle && obstacle->isVisible()) {
                const auto point = articleReturn->parentItem()->mapFromScene(
                    obstacle->mapToScene(QPointF(0, obstacle->height())));
                bottom = qMax(bottom, point.y());
            }
        }
        return bottom + largeSpacing;
    };
    QTRY_COMPARE(articleReturn->y(), expectedReturnY());
    QVERIFY(QMetaObject::invokeMethod(articleWorkflow, "cancelTravel"));
    QTRY_VERIFY(!articleReturn->isVisible());
    checkStatusWidgetTaps(coordinate, status, ruler, profiles, tap);
    if (QTest::currentTestFailed())
        return;
    checkOverlappingMapControls(map, profiles, ruler, compact, item, tap);
    if (QTest::currentTestFailed())
        return;
    QVERIFY(status->isVisible());
    source->report({24.159547, 56.92607}, 120);
    QTRY_VERIFY(!status->isVisible());
    QVERIFY(articleWorkflow->setProperty("travelContext", QVariant::fromValue(QVariantMap{})));
    QTRY_VERIFY(articleReturn->isVisible());
    QTRY_COMPARE(articleReturn->y(), expectedReturnY());
    if (compact) {
        QVERIFY(compass->isVisible());
        compass->setVisible(false);
        QTRY_COMPARE(articleReturn->y(), expectedReturnY());
        QVERIFY(topActions->isVisible());
        topActions->setVisible(false);
        QTRY_COMPARE(articleReturn->y(), qreal(largeSpacing));
        topActions->setVisible(true);
        QTRY_COMPARE(articleReturn->y(), expectedReturnY());
        compass->setVisible(true);
        QTRY_COMPARE(articleReturn->y(), expectedReturnY());
    }
}

template<class Tap>
static void openCoordinateFormatAfterLayout(QQuickWindow *window, const Tap &tap)
{
    // Toggling a widget can rebuild the repeater before its RowLayout is
    // polished. Observe the same button and scene bounds across presentations.
    const auto formatButton = [window] {
        return sceneItem(window->contentItem(), QStringLiteral("widgetFormat-coordinates_map_center"));
    };
    const auto formatBounds = [](QQuickItem *button) {
        return button->mapRectToScene(button->boundingRect());
    };
    QTRY_VERIFY(formatButton());
    QPointer<QQuickItem> button = formatButton();
    qInfo() << "coordinate format before polish" << button.data() << formatBounds(button);
    revealControl(button);
    QVERIFY(button);
    const auto offset = button->x();
    const auto delayedX = offset - button->width();
    button->setX(delayedX);
    const auto staleCenter = formatBounds(button).center();
    bool restored = false;
    QObject context;
    QVERIFY(QMetaObject::invokeMethod(&context, [button, offset, delayedX, &restored] {
        if (button && button->x() == delayedX)
            button->setX(offset);
        restored = true;
    }, Qt::QueuedConnection));
    QTRY_VERIFY(restored);
    QVERIFY(waitForFramePresentation(window));
    button = formatButton();
    QVERIFY(button);
    revealControl(button);
    const auto bounds = formatBounds(button);
    QVERIFY(!bounds.contains(staleCenter));
    qInfo() << "coordinate format first frame" << button.data() << bounds;
    QVERIFY(waitForFramePresentation(window));
    QVERIFY(button && button == formatButton());
    QCOMPARE(formatBounds(button), bounds);
    QSignalSpy clicked(button.data(), SIGNAL(clicked()));
    QVERIFY(clicked.isValid());
    QVERIFY(!bounds.isEmpty());
    QVERIFY(tap("widgetFormat-coordinates_map_center", bounds));
    QTRY_COMPARE(clicked.count(), 1);
    qInfo() << "coordinate format clicked" << button.data() << formatButton();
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
    const auto layersReady = [window] {
        waitForLayers(window);
        return !QTest::currentTestFailed();
    };
    const auto tap = [&](const char *name, const QRectF &expectedBounds = QRectF()) {
        QPoint point;
        const auto ready = [&] {
            auto *control = item(name);
            if (!control || !control->isVisible() || !control->isEnabled())
                return false;
            revealControl(control);
            if (item(name) != control || control->width() <= 0 || control->height() <= 0)
                return false;
            if (!expectedBounds.isEmpty() && control->mapRectToScene(control->boundingRect()) != expectedBounds)
                return false;
            point = sceneCenter(control);
            for (auto *parent = control; parent; parent = parent->parentItem()) {
                if (parent->opacity() <= 0 || (parent->clip() && !parent->contains(parent->mapFromScene(point))))
                    return false;
            }
            return QRect(QPoint(), window->size()).contains(point);
        };
        if (!QTest::qWaitFor(ready))
            return false;
        qInfo() << "coordinate widget touch" << name << point << window->size();
        QTest::touchEvent(window, touch).press(0, point, window);
        QTest::touchEvent(window, touch).release(0, point, window);
        return true;
    };
    auto *profilesAction = window->findChild<QObject *>(QStringLiteral("profilesAction"));
    QVERIFY(profilesAction && QMetaObject::invokeMethod(profilesAction, "trigger"));
    QVERIFY(layersReady());
    QVERIFY(tap("configureMapWidgets"));
    QVERIFY(layersReady());
    QTRY_VERIFY(item("showWidget-coordinates_current_location"));
    QVERIFY(tap("showWidget-coordinates_map_center"));
    QTRY_VERIFY(item("showWidget-coordinates_map_center")
                && item("showWidget-coordinates_map_center")->property("checked").toBool());
    QVERIFY(tap("showWidget-coordinates_current_location"));
    QTRY_VERIFY(item("showWidget-coordinates_current_location")
                && item("showWidget-coordinates_current_location")->property("checked").toBool());
    openCoordinateFormatAfterLayout(window, tap);
    if (QTest::currentTestFailed())
        return;
    QVERIFY(tap("widgetCoordinateFormatChoice"));
    const auto choice = [&] { return item("widgetCoordinateFormatChoice"); };
    QVERIFY(choice());
    auto *popup = choice()->property("popup").value<QObject *>();
    QVERIFY(popup);
    QTRY_VERIFY(popup->property("opened").toBool());
    QVERIFY(tap("widgetCoordinateFormat-builtin:dms"));
    QTRY_VERIFY(!popup->property("visible").toBool());
    QTRY_VERIFY(choice() && choice()->property("currentValue").toString() == dms);
    QVERIFY(tap("applyWidgetCoordinateFormat"));
    QTRY_VERIFY(!item("applyWidgetCoordinateFormat")
                || !item("applyWidgetCoordinateFormat")->isVisible());
    QVERIFY(layersReady());
    QVERIFY(QMetaObject::invokeMethod(item("widgetsPage"), "closeRequested"));
    QVERIFY(layersReady());
    QVERIFY(QMetaObject::invokeMethod(item("profilesPage"), "closeRequested"));
    QVERIFY(layersReady());
    QCOMPARE(source->starts, 1);

    const auto centerText = CoordinateFormats::format(dms, map->center());
    const auto widgetText = [&](const char *name) {
        auto *button = item(name);
        return button && button->isVisible() ? button->property("text").toString() : QString();
    };
    QTRY_COMPARE(widgetText("mapWidget-coordinates_map_center"), centerText);
    QTRY_COMPARE(widgetText("mapWidget-coordinates_current_location"), QStringLiteral("Searching for GPS…"));
    QVERIFY(!item("mapWidget-coordinates_current_location")->isEnabled());
    auto *status = item("mapStatusMessage");
    auto *centerButton = item("mapWidget-coordinates_map_center");
    QVERIFY(status && centerButton);
    QTRY_VERIFY(status->isVisible());
    QTRY_VERIFY(centerButton->mapToScene(QPointF()).y()
                >= status->mapToScene(QPointF(0, status->height())).y());
    QVERIFY(profiles.setWidgetVisible(QStringLiteral("radius_ruler"), true));
    QTRY_VERIFY(item("radiusRulerLayer") && item("radiusRulerLayer")->isVisible());
    QVERIFY(status->isVisible());
    auto *mapPage = window->findChild<QObject *>(QStringLiteral("mainMapPage"));
    QVERIFY(mapPage);
    QSignalSpy notifications(mapPage, SIGNAL(notificationRequested(QString)));
    QVERIFY(notifications.isValid());
    QVERIFY(tap("mapWidget-coordinates_map_center"));
    QTRY_COMPARE(QGuiApplication::clipboard()->text(), centerText);
    QCOMPARE(notifications.size(), 1);
    QCOMPARE(notifications.takeFirst().at(0).toString(), QStringLiteral("Copied to clipboard"));
    QVERIFY(status->isVisible());
    QVERIFY(tap("mapWidget-radius_ruler"));
    QTRY_COMPARE(profiles.radiusRulerMode(), 1);
    QVERIFY(status->isVisible());
    QVERIFY(profiles.setWidgetVisible(QStringLiteral("radius_ruler"), false));
    const QPointF fix(24.171577, 56.92507);
    source->report(fix, 120);
    const auto currentText = CoordinateFormats::format(ddd, fix);
    QTRY_COMPARE(widgetText("mapWidget-coordinates_current_location"), currentText);
    auto *measureAction = window->findChild<QObject *>(QStringLiteral("measureRouteAction"));
    QVERIFY(measureAction && QMetaObject::invokeMethod(measureAction, "trigger"));
    QTRY_VERIFY(window->property("measuring").toBool());
    QTRY_VERIFY(widgetText("mapWidget-coordinates_map_center").isEmpty());
    QTRY_VERIFY(widgetText("mapWidget-coordinates_current_location").isEmpty());
    QVERIFY(QMetaObject::invokeMethod(window, "stopMeasurement"));
    QTRY_VERIFY(!window->property("measuring").toBool());
    QTRY_COMPARE(widgetText("mapWidget-coordinates_current_location"), currentText);
    saveScreenshot(window, QStringLiteral("phone-coordinate-widgets.png"));
    QVERIFY(tap("mapWidget-coordinates_map_center"));
    QTRY_COMPARE(QGuiApplication::clipboard()->text(), centerText);
    QVERIFY(tap("mapWidget-coordinates_current_location"));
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

void LocationTest::appliesProfileAngleToLiveBearing()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("bearing.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    QVERIFY(profiles.setWidgetVisible(QStringLiteral("trueBearing"), true));
    MapMarkers markers(directory.filePath(QStringLiteral("markers.json")));
    const QPointF origin(24.16, 56.93);
    auto *source = new TestPositionSource;
    MapLocation location(source);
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
    map->restoreMaps({QUrl::fromLocalFile(QStringLiteral(OSMLIN_TEST_MAP))}, origin, 16);
    QTRY_VERIFY(map->mapAvailable());
    const auto item = [window](const char *name) { return sceneItem(window->contentItem(), QString::fromLatin1(name)); };
    auto *touch = QTest::createTouchDevice();
    const auto tap = [window, touch, &item](const char *name) { return CheckedTouch::tapControl(window, touch, item(name)); };
    const auto layersReady = [window] { waitForLayers(window); return !QTest::currentTestFailed(); };
    QVERIFY(tap("myLocation"));
    QTRY_COMPARE(source->starts, 1);
    source->report(origin, 100);
    QTRY_VERIFY(item("mapWidget-trueBearing"));
    // Exercise the real settings route against this injected synthetic location.
    const auto syntheticSouth = origin + QPointF(0, -0.01);
    QVERIFY(markers.add(QStringLiteral("Synthetic South"), syntheticSouth));
    QTRY_COMPARE(item("mapWidget-trueBearing")->property("text").toString(), QStringLiteral("180°"));
    QPointer<QObject> settingsAction = window->findChild<QObject *>(QStringLiteral("settingsAction"));
    QVERIFY(settingsAction && QMetaObject::invokeMethod(settingsAction.data(), "trigger"));
    QVERIFY(layersReady());
    QTRY_VERIFY(item("settingsEditProfile-car"));
    QVERIFY(tap("settingsEditProfile-car"));
    QVERIFY(layersReady());
    QTRY_VERIFY(item("profileTargetGeneralEntry"));
    QVERIFY(tap("profileTargetGeneralEntry"));
    QVERIFY(layersReady());
    QTRY_VERIFY(item("profileTargetAngle"));
    QVERIFY(tap("profileTargetAngle"));
    auto *sheet = window->findChild<QObject *>(QStringLiteral("profileDistanceSheet"));
    QTRY_VERIFY(sheet && sheet->property("opened").toBool());
    QTRY_VERIFY(item("profileAngleChoice-2"));
    QVERIFY(tap("profileAngleChoice-2"));
    QCOMPARE(sheet->property("selectedUnit").toInt(), int(UnitFormatter::Mils));
    QVERIFY(tap("applyProfileDistance"));
    QTRY_VERIFY(!sheet->property("visible").toBool());
    QCOMPARE(profiles.active(), QStringLiteral("default"));
    QCOMPARE(profiles.angleUnitForProfile(QStringLiteral("car")), int(UnitFormatter::Mils));
    QCOMPARE(profiles.angleUnit(), UnitFormatter::SignedDegrees);
    QVERIFY(item("profileTargetGeneral"));
    QVERIFY(QMetaObject::invokeMethod(item("profileTargetGeneral"), "closeRequested"));
    QVERIFY(layersReady());
    QVERIFY(item("profileTargetHub"));
    QVERIFY(QMetaObject::invokeMethod(item("profileTargetHub"), "closeRequested"));
    QVERIFY(layersReady());
    QVERIFY(item("settingsLandingPage"));
    QVERIFY(QMetaObject::invokeMethod(item("settingsLandingPage"), "closeRequested"));
    QVERIFY(layersReady());
    QTRY_VERIFY(item("mapWidget-trueBearing") && item("mapWidget-trueBearing")->isVisible());
    QTRY_COMPARE(item("mapWidget-trueBearing")->property("text").toString(), QStringLiteral("180°"));
    // Deliberate profile activation is separate from editing an inactive profile.
    profiles.setActive(QStringLiteral("car"));
    QCOMPARE(profiles.active(), QStringLiteral("car"));
    QVERIFY(profiles.setWidgetVisible(QStringLiteral("trueBearing"), true));
    QTRY_VERIFY(item("mapWidget-trueBearing") && item("mapWidget-trueBearing")->isVisible());
    QTRY_COMPARE(item("mapWidget-trueBearing")->property("text").toString(), QStringLiteral("3200 mil"));
    profiles.setActive(QStringLiteral("default"));
    QCOMPARE(profiles.active(), QStringLiteral("default"));
    QTRY_VERIFY(item("mapWidget-trueBearing") && item("mapWidget-trueBearing")->isVisible());
    QTRY_COMPARE(item("mapWidget-trueBearing")->property("text").toString(), QStringLiteral("180°"));
    QVERIFY(QMetaObject::invokeMethod(settingsAction.data(), "trigger"));
    QVERIFY(layersReady());
    QTRY_VERIFY(item("settingsEditProfile-default"));
    QVERIFY(tap("settingsEditProfile-default"));
    QVERIFY(layersReady());
    QTRY_VERIFY(item("profileTargetGeneralEntry"));
    QVERIFY(tap("profileTargetGeneralEntry"));
    QVERIFY(layersReady());
    QTRY_VERIFY(item("profileTargetAngle"));
    QVERIFY(tap("profileTargetAngle"));
    sheet = window->findChild<QObject *>(QStringLiteral("profileDistanceSheet"));
    QTRY_VERIFY(sheet && sheet->property("opened").toBool());
    QVERIFY(tap("profileAngleChoice-2"));
    QVERIFY(tap("applyProfileDistance"));
    QTRY_COMPARE(profiles.angleUnit(), UnitFormatter::Mils);
    QVERIFY(item("profileTargetGeneral"));
    QVERIFY(QMetaObject::invokeMethod(item("profileTargetGeneral"), "closeRequested"));
    QVERIFY(layersReady());
    QVERIFY(item("profileTargetHub"));
    QVERIFY(QMetaObject::invokeMethod(item("profileTargetHub"), "closeRequested"));
    QVERIFY(layersReady());
    QVERIFY(item("settingsLandingPage"));
    QVERIFY(QMetaObject::invokeMethod(item("settingsLandingPage"), "closeRequested"));
    QVERIFY(layersReady());
    QTRY_VERIFY(item("mapWidget-trueBearing") && item("mapWidget-trueBearing")->isVisible());
    QTRY_COMPARE(item("mapWidget-trueBearing")->property("text").toString(), QStringLiteral("3200 mil"));
    QVERIFY(settingsAction);
    QVERIFY(QMetaObject::invokeMethod(settingsAction.data(), "trigger"));
    QVERIFY(layersReady());
    QVERIFY(tap("settingsEditProfile-default"));
    QVERIFY(layersReady());
    QVERIFY(tap("profileTargetGeneralEntry"));
    QVERIFY(layersReady());
    QVERIFY(tap("profileTargetAngle"));
    sheet = window->findChild<QObject *>(QStringLiteral("profileDistanceSheet"));
    QTRY_VERIFY(sheet && sheet->property("opened").toBool());
    QVERIFY(tap("profileAngleChoice-0"));
    QVERIFY(tap("applyProfileDistance"));
    QTRY_COMPARE(profiles.angleUnit(), UnitFormatter::SignedDegrees);
    QVERIFY(item("profileTargetGeneral"));
    QVERIFY(QMetaObject::invokeMethod(item("profileTargetGeneral"), "closeRequested"));
    QVERIFY(layersReady());
    QVERIFY(item("profileTargetHub"));
    QVERIFY(QMetaObject::invokeMethod(item("profileTargetHub"), "closeRequested"));
    QVERIFY(layersReady());
    QVERIFY(item("settingsLandingPage"));
    QVERIFY(QMetaObject::invokeMethod(item("settingsLandingPage"), "closeRequested"));
    QVERIFY(layersReady());
    QTRY_VERIFY(item("mapWidget-trueBearing") && item("mapWidget-trueBearing")->isVisible());
    QTRY_COMPARE(item("mapWidget-trueBearing")->property("text").toString(), QStringLiteral("180°"));
}
