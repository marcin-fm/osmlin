#include "mapview/astronomy/AstronomyTest.h"
#include "mapview/MainWindow.h"
#include "mapview/TestSupport.h"
#include "mapview/location/TestPositionSource.h"
#include "settings/ApplicationProfiles.h"
#include "map/MapSession.h"
#include "map/MapView.h"
#include "location/MapLocation.h"
#include "astronomy/SunriseSunset.h"

#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QScopeGuard>
#include <QSensorBackend>
#include <QSensorManager>
#include <QSettings>
#include <QTemporaryDir>
#include <QTimeZone>
#include <QtTest>

#include <cmath>
#include <limits>

using namespace MapViewTestSupport;

namespace {
class TestLightSensor : public QSensorBackend
{
public:
    explicit TestLightSensor(QSensor *sensor)
        : QSensorBackend(sensor), m_reading(setReading<QLightReading>(nullptr))
    {
    }

    void start() override {}
    void stop() override {}

    void report(qreal lux)
    {
        m_reading->setTimestamp(++m_timestamp);
        m_reading->setLux(lux);
        newReadingAvailable();
    }

private:
    QLightReading *m_reading;
    quint64 m_timestamp = 0;
};

class TestLightFactory : public QSensorBackendFactory
{
public:
    QSensorBackend *createBackend(QSensor *sensor) override
    {
        backend = new TestLightSensor(sensor);
        return backend;
    }

    TestLightSensor *backend = nullptr;
};
}

void AstronomyTest::selectsMapModeFromAmbientLight()
{
    const QByteArray type(QLightSensor::sensorType);
    const QByteArray identifier("osmlin-test-ambient-light");
    const auto previousDefault = QSensor::defaultSensorForType(type);
    TestLightFactory factory;
    QSensorManager::registerBackend(type, identifier, &factory);
    QSensorManager::setDefaultBackend(type, identifier);
    const auto cleanup = qScopeGuard([&] {
        QSensorManager::setDefaultBackend(type, previousDefault);
        QSensorManager::unregisterBackend(type, identifier);
    });

    MapView map;
    QSignalSpy nightChanges(&map, &MapView::nightColorsChanged);
    QVERIFY(map.lightSensorAvailable());
    map.setPalette(MapView::LightSensor);
    QVERIFY(factory.backend);
    QVERIFY(!map.nightColors());
    factory.backend->report(101);
    QVERIFY(!map.nightColors());
    factory.backend->report(-1);
    QVERIFY(!map.nightColors());
    factory.backend->report(100);
    QVERIFY(map.nightColors());
    QCOMPARE(nightChanges.size(), 1);
    QVERIFY(map.property("nightColors").toBool());
    factory.backend->report(150);
    QVERIFY(map.nightColors());
    map.setPalette(MapView::Day);
    QVERIFY(!map.nightColors());
    QCOMPARE(nightChanges.size(), 2);
    map.setPalette(MapView::LightSensor);
    factory.backend->report(150);
    QVERIFY(!map.nightColors());
    factory.backend->report(100);
    QVERIFY(map.nightColors());
    map.previewMapMode(MapView::Day);
    QVERIFY(!map.nightColors());
    map.endMapModePreview();
    QVERIFY(!map.nightColors());
    factory.backend->report(100);
    QVERIFY(map.nightColors());
}

void AstronomyTest::suppressesAmbientChangesThroughTenSeconds()
{
    using namespace std::chrono;
    AmbientLightPolicy policy;
    const AmbientLightPolicy::Clock::time_point start{};
    policy.enter();
    QVERIFY(!policy.read(101, start));
    QVERIFY(!policy.read(-1, start));
    QVERIFY(!policy.read(std::numeric_limits<double>::quiet_NaN(), start));
    QVERIFY(!policy.read(std::numeric_limits<double>::infinity(), start));
    QVERIFY(policy.read(100, start));
    QVERIFY(policy.night());
    QVERIFY(!policy.read(150, start + milliseconds(10000)));
    QVERIFY(!policy.read(100, start + milliseconds(10000)));
    QVERIFY(!policy.read(-1, start + milliseconds(10000)));
    QVERIFY(!policy.read(std::numeric_limits<double>::quiet_NaN(), start + milliseconds(10000)));
    QVERIFY(policy.read(150, start + milliseconds(10001)));
    QVERIFY(!policy.night());

    QVERIFY(!policy.read(100, start + milliseconds(20001)));
    QVERIFY(policy.read(100, start + milliseconds(20002)));
    policy.enter();
    QVERIFY(policy.night());
    QVERIFY(policy.read(150, start + milliseconds(20002)));
    QVERIFY(policy.read(100, start + milliseconds(30003)));
    policy.exit();
    QVERIFY(!policy.night());
    policy.enter();
    QVERIFY(policy.read(100, start + milliseconds(30003)));
}

void AstronomyTest::calculatesSunriseAndSunset()
{
    using namespace SunriseSunset;
    const QTimeZone utc = QTimeZone::utc();
    const QTimeZone newYork("America/New_York");
    const QGeoCoordinate manhattan(40.7128, -74.006);
    const QDate equinox(2025, 3, 20);
    const auto times = onDate(manhattan, equinox, newYork);
    QVERIFY(times.sunrise.isValid() && times.sunset.isValid());
    QCOMPARE(times.sunrise.date(), equinox);
    QCOMPARE(times.sunrise.offsetFromUtc(), -4 * 3600);
    QVERIFY(qAbs(times.sunrise.time().secsTo(QTime(6, 58))) <= 120);
    QVERIFY(qAbs(times.sunset.time().secsTo(QTime(19, 8))) <= 120);
    QCOMPARE(onDate(manhattan, equinox, utc).sunrise, times.sunrise);

    QCOMPARE(isDaytime(manhattan, times.sunrise.addMSecs(-1)), std::optional(false));
    QCOMPARE(isDaytime(manhattan, times.sunrise), std::optional(true));
    QCOMPARE(isDaytime(manhattan, times.sunset.addMSecs(-1)), std::optional(true));
    QCOMPARE(isDaytime(manhattan, times.sunset), std::optional(false));
    QCOMPARE(nextEvent(manhattan, times.sunrise.addSecs(-60), Event::Next), times.sunrise);
    QCOMPARE(nextEvent(manhattan, times.sunrise, Event::Next), times.sunset);
    QCOMPARE(nextEvent(manhattan, times.sunset, Event::Sunset),
             onDate(manhattan, equinox.addDays(1), newYork).sunset);

    const QDate dstStart(2025, 3, 9);
    const QDateTime beforeTransition(dstStart.addDays(-1), QTime(21, 0), newYork);
    const auto afterTransition = nextEvent(manhattan, beforeTransition, Event::Sunrise);
    QCOMPARE(afterTransition.date(), dstStart);
    QCOMPARE(afterTransition.offsetFromUtc() - beforeTransition.offsetFromUtc(), 3600);
    QCOMPARE(afterTransition, onDate(manhattan, dstStart, newYork).sunrise);

    // The fall-back day is 25 hours long, but solar events remain unique
    // instants with the post-transition local offset.
    const QDate dstEnd(2025, 11, 2);
    const auto fallBack = onDate(manhattan, dstEnd, newYork);
    QVERIFY(fallBack.sunrise.isValid() && fallBack.sunset.isValid());
    QCOMPARE(fallBack.sunrise.date(), dstEnd);
    QCOMPARE(fallBack.sunset.date(), dstEnd);
    QCOMPARE(fallBack.sunrise.offsetFromUtc(), -5 * 3600);
    QCOMPARE(fallBack.sunset.offsetFromUtc(), -5 * 3600);
    QVERIFY(qAbs(fallBack.sunrise.time().secsTo(QTime(6, 29))) <= 120);
    QVERIFY(qAbs(fallBack.sunset.time().secsTo(QTime(16, 49))) <= 120);
    QCOMPARE(nextEvent(manhattan, fallBack.sunrise, Event::Next), fallBack.sunset);
    QCOMPARE(nextEvent(manhattan, fallBack.sunset, Event::Sunset),
             onDate(manhattan, dstEnd.addDays(1), newYork).sunset);
    QVERIFY(!nextEvent(manhattan, QDateTime(), Event::Sunrise).isValid());
}

void AstronomyTest::checksPolarDayAndNight()
{
    using namespace SunriseSunset;
    const auto utc = QTimeZone::utc();
    const QGeoCoordinate longyearbyen(78.2232, 15.6469);
    const QDateTime summer(QDate(2025, 6, 21), QTime(0, 0), utc);
    const QDateTime winter(QDate(2025, 12, 21), QTime(12, 0), utc);
    QCOMPARE(isDaytime(longyearbyen, summer), std::optional(true));
    QCOMPARE(isDaytime(longyearbyen, winter), std::optional(false));
    QVERIFY(!nextEvent(longyearbyen, summer, Event::Next).isValid());
    QVERIFY(!nextEvent(longyearbyen, winter, Event::Next).isValid());
    QVERIFY(!isDaytime(QGeoCoordinate(), summer).has_value());
}

void AstronomyTest::calculatesLocalSolarEvents_data()
{
    QTest::addColumn<QGeoCoordinate>("location");
    QTest::addColumn<QByteArray>("zoneId");
    QTest::addColumn<QTime>("rise");
    QTest::addColumn<QTime>("setTime");
    QTest::addColumn<int>("offset");
    QTest::newRow("Tokyo") << QGeoCoordinate(35.6762, 139.6503) << QByteArray("Asia/Tokyo")
                           << QTime(5, 45) << QTime(17, 53) << 9 * 3600;
    QTest::newRow("Kathmandu") << QGeoCoordinate(27.7172, 85.3240) << QByteArray("Asia/Kathmandu")
                               << QTime(6, 8) << QTime(18, 16) << (5 * 3600 + 45 * 60);
}

void AstronomyTest::calculatesLocalSolarEvents()
{
    QFETCH(QGeoCoordinate, location);
    QFETCH(QByteArray, zoneId);
    QFETCH(QTime, rise);
    QFETCH(QTime, setTime);
    QFETCH(int, offset);
    const QDate equinox(2025, 3, 20);
    const auto times = SunriseSunset::onDate(location, equinox, QTimeZone(zoneId));
    QVERIFY(times.sunrise.isValid() && times.sunset.isValid());
    QCOMPARE(times.sunrise.date(), equinox);
    QCOMPARE(times.sunset.date(), equinox);
    QCOMPARE(times.sunrise.offsetFromUtc(), offset);
    QCOMPARE(times.sunset.offsetFromUtc(), offset);
    if (zoneId == "Asia/Tokyo")
        QVERIFY(times.sunrise.toUTC().date() < equinox);
    QVERIFY(qAbs(times.sunrise.time().secsTo(rise)) <= 120);
    QVERIFY(qAbs(times.sunset.time().secsTo(setTime)) <= 120);
}

void AstronomyTest::configuresDesktopSolarWidgetMode()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("solar.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(
        engine, {{QStringLiteral("width"), 1024}, {QStringLiteral("height"), 800},
                 {QStringLiteral("profiles"), QVariant::fromValue(&profiles)}});
    QVERIFY(window);
    auto *action = window->findChild<QObject *>(QStringLiteral("profilesAction"));
    QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
    QVERIFY(layersReady(window));

    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    const auto click = [&](const char *name) {
        QTRY_VERIFY2(item(name) && item(name)->isVisible() && item(name)->isEnabled(), name);
        auto *control = item(name);
        revealControl(control);
        const auto point = sceneCenter(control);
        QVERIFY2(QRect(QPoint(), window->size()).contains(point), name);
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, point);
    };
    click("configureMapWidgets");
    QVERIFY(layersReady(window));
    click("solarWidgetSettings-day_night_mode_sun_position");
    auto *dialog = window->findChild<QObject *>(QStringLiteral("solarWidgetSettingsDialog"));
    QVERIFY(dialog);
    QTRY_VERIFY(dialog->property("opened").toBool());
    QTRY_VERIFY(item("solarWidgetEvent") && item("solarWidgetEvent")->isVisible());
    auto *choice = item("solarWidgetEvent");
    QCOMPARE(choice->property("currentValue").toString(), QString());
    click("solarWidgetEvent");
    click("solarEvent-day_night_mode_sunset");
    QTRY_COMPARE(choice->property("currentValue").toString(), QStringLiteral("day_night_mode_sunset"));
    QVERIFY(QMetaObject::invokeMethod(dialog, "accept"));
    QTRY_VERIFY(!dialog->property("visible").toBool());
    QVERIFY(!window->grabWindow().isNull());
    click("solarWidgetSettings-day_night_mode_sun_position");
    QTRY_VERIFY(dialog->property("opened").toBool());
    QCOMPARE(choice->property("currentValue").toString(), QStringLiteral("day_night_mode_sunset"));
    saveScreenshot(window, QStringLiteral("desktop-solar-widget-mode.png"));
}

template<class Find, class Tap>
static void selectSunsetWidget(QQuickWindow *window, const QString &id, const QString &sunsetId,
                               const Find &item, const Tap &tap)
{
    auto *profilesAction = window->findChild<QObject *>(QStringLiteral("profilesAction"));
    QVERIFY(profilesAction && QMetaObject::invokeMethod(profilesAction, "trigger"));
    QVERIFY(layersReady(window));
    tap(QStringLiteral("configureMapWidgets"));
    QVERIFY(layersReady(window));
    const auto pageName = QStringLiteral("widgetsPage");
    QTRY_VERIFY(item(pageName));
    tap(QStringLiteral("showWidget-") + id);
    QTRY_VERIFY(item(QStringLiteral("showWidget-") + id)
                && item(QStringLiteral("showWidget-") + id)->property("checked").toBool());
    window->grabWindow();
    tap(QStringLiteral("solarWidgetSettings-") + id);
    auto *dialog = window->findChild<QObject *>(QStringLiteral("solarWidgetModeDialog"));
    QVERIFY(dialog);
    QTRY_VERIFY(dialog->property("opened").toBool());
    const auto checked = [&](const QString &event) {
        const auto *choice = item(QStringLiteral("solarMode-") + event);
        return choice && choice->isVisible() && choice->property("checked").toBool();
    };
    QTRY_VERIFY(checked(QString()));
    saveScreenshot(window, QStringLiteral("phone-solar-mode.png"));
    tap(QStringLiteral("solarMode-") + sunsetId);
    QTRY_VERIFY(!dialog->property("visible").toBool());
    tap(QStringLiteral("solarWidgetSettings-") + id);
    QTRY_VERIFY(dialog->property("opened").toBool());
    QTRY_VERIFY(checked(sunsetId));
    QTest::keyClick(window, Qt::Key_Escape);
    QTRY_VERIFY(!dialog->property("visible").toBool());
    QVERIFY(QMetaObject::invokeMethod(item(pageName), "closeRequested"));
    QVERIFY(layersReady(window));
    QVERIFY(QMetaObject::invokeMethod(item(QStringLiteral("profilesPage")), "closeRequested"));
    QVERIFY(layersReady(window));
}

template<class Tap>
static void selectAutomaticMapMode(QQuickWindow *window, MapView *map, const Tap &tap)
{
    auto *configure = window->findChild<QObject *>(QStringLiteral("configureMapAction"));
    QVERIFY(configure && QMetaObject::invokeMethod(configure, "trigger"));
    QVERIFY(layersReady(window));
    tap(QStringLiteral("openMapMode"));
    tap(QStringLiteral("mapMode3"));
    tap(QStringLiteral("applyMapMode"));
    QTRY_COMPARE(map->palette(), MapView::Automatic);
    auto *close = window->findChild<QObject *>(QStringLiteral("closeConfigureMap"));
    QVERIFY(close && QMetaObject::invokeMethod(close, "trigger"));
    QVERIFY(layersReady(window));
}

void AstronomyTest::showsSolarWidgetsWithTouch()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("solar.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    const auto id = QStringLiteral("day_night_mode_sun_position");
    const auto sunsetId = QStringLiteral("day_night_mode_sunset");
    QVERIFY(!profiles.setSolarWidgetTimeLeft(QStringLiteral("altitude"), false));
    QVERIFY(!profiles.setSolarWidgetEvent(QStringLiteral("unknown")));

    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(
        engine, {{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                 {QStringLiteral("profiles"), QVariant::fromValue(&profiles)}},
        MainWindowReady::Exposed);
    QVERIFY(window);
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    MapSession session(*map, settings, &profiles);
    map->restoreMaps({QUrl::fromLocalFile(QStringLiteral(OSMLIN_TEST_MAP))}, {24.159547, 56.92607}, 16);
    QTRY_VERIFY(map->mapAvailable());
    QTRY_COMPARE(map->zoom(), 16);
    QTRY_VERIFY(hasMapDetail(mapImage(window)));

    const auto item = [window](const QString &name) {
        return sceneItem(window->contentItem(), name);
    };
    const auto value = [&] {
        const auto *button = item(QStringLiteral("mapWidget-") + id);
        return button && button->isVisible() ? button->property("text").toString() : QString();
    };
    const auto tap = [&, touch = QTest::createTouchDevice()](const QString &name) {
        QTRY_VERIFY2(item(name) && item(name)->isVisible() && item(name)->isEnabled(), qPrintable(name));
        auto *control = item(name);
        revealControl(control);
        const auto point = sceneCenter(control);
        QVERIFY2(QRect(QPoint(), window->size()).contains(point), qPrintable(name));
        QTest::touchEvent(window, touch).press(0, point, window);
        QTest::touchEvent(window, touch).release(0, point, window);
    };
    selectSunsetWidget(window, id, sunsetId, item, tap);
    if (QTest::currentTestFailed())
        return;
    QTRY_VERIFY(value().startsWith(QStringLiteral("Sunset · ")) && value().endsWith(QStringLiteral(" h")));

    // The device panel follows solar, and must move up and back when that
    // intermediate panel is disabled and re-enabled.
    const auto deviceName = QStringLiteral("mapWidget-plain_time");
    QVERIFY(profiles.setWidgetPlacement(QStringLiteral("plain_time"), QStringLiteral("right")));
    QVERIFY(profiles.setWidgetVisible(QStringLiteral("plain_time"), true));
    const auto deviceY = [&] {
        const auto *clock = item(deviceName);
        return clock && clock->isVisible() ? clock->mapToScene(QPointF()).y() : qQNaN();
    };
    const auto belowSolar = [&] {
        const auto *solar = item(QStringLiteral("mapWidget-") + id);
        return solar && solar->isVisible() && solar->height() > 0
            && deviceY() >= solar->mapToScene(QPointF(0, solar->height())).y();
    };
    QTRY_VERIFY(belowSolar());
    const qreal withSolar = deviceY();
    QVERIFY(profiles.setWidgetVisible(id, false));
    QTRY_VERIFY(value().isEmpty());
    QTRY_VERIFY(deviceY() < withSolar);
    QVERIFY(profiles.setWidgetVisible(id, true));
    QTRY_VERIFY(!value().isEmpty());
    QTRY_COMPARE(deviceY(), withSolar);
    QVERIFY(profiles.setWidgetVisible(QStringLiteral("plain_time"), false));
    QTRY_VERIFY(!item(deviceName) || !item(deviceName)->isVisible());

    tap(QStringLiteral("mapWidget-") + id);
    QTRY_VERIFY(value().startsWith(QStringLiteral("Sunset · ")) && !value().endsWith(QStringLiteral(" h")));
    saveScreenshot(window, QStringLiteral("phone-solar-widget.png"));

    selectAutomaticMapMode(window, map, tap);
    if (QTest::currentTestFailed())
        return;
    const QGeoCoordinate center(map->center().y(), map->center().x());
    QCOMPARE(map->nightColors(), !SunriseSunset::isDaytime(center, QDateTime::currentDateTime()).value());

    auto *source = new TestPositionSource;
    MapLocation location(source);
    map->setLocation(&location);
    const auto now = QDateTime::currentDateTimeUtc();
    const double utcHours = QTime(0, 0).secsTo(now.time()) / 3600.0;
    const double nightLongitude = std::remainder(-15 * utcHours, 360.0);
    source->report({nightLongitude, 0}, 0);
    QVERIFY(map->nightColors());
    source->report({std::remainder(nightLongitude + 180, 360.0), 0}, 1);
    QVERIFY(!map->nightColors());
    map->setLocation(nullptr);
    QCOMPARE(map->nightColors(), !SunriseSunset::isDaytime(center, QDateTime::currentDateTime()).value());

    ApplicationProfiles reopened(settings);
    QCOMPARE(reopened.widgets(), profiles.widgets());
    profiles.setActive(QStringLiteral("pedestrian"));
    QTRY_VERIFY(value().isEmpty());
    QCOMPARE(map->palette(), MapView::Day);
    profiles.setActive(QStringLiteral("bicycle"));
    QCOMPARE(map->palette(), MapView::Automatic);
    profiles.setActive(QStringLiteral("default"));
    QCOMPARE(map->palette(), MapView::Automatic);
    QTRY_VERIFY(value().startsWith(QStringLiteral("Sunset · ")) && !value().endsWith(QStringLiteral(" h")));
    profiles.resetWidgets();
    QVERIFY(profiles.setWidgetVisible(id, true));
    QTRY_VERIFY(value().endsWith(QStringLiteral(" h")));
}
