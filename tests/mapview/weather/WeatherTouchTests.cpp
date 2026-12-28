#include <OsmAndCore/QtExtensions.h>

#include "WeatherTest.h"
#include "mapview/CheckedTouch.h"
#include "mapview/TestSupport.h"
#include "mapview/weather/WeatherTestSupport.h"
#include "map/MapView.h"
#include "offline-maps/MapDownloads.h"
#include "weather/WeatherForecast.h"

#include <QFile>
#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QSettings>
#include <QTemporaryDir>
#include <QtTest>

#include <OsmAndCore/Map/GeoBandSettings.h>
#include <OsmAndCore/Map/WeatherTileResourcesManager.h>

using namespace MapViewTestSupport;

void WeatherTest::opensOfflineWeatherThroughWorkflow()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("weather.ini")), QSettings::IniFormat);
    WeatherForecast weather(settings);
    MapDownloads downloads(directory.path());
    const auto weatherFile = directory.filePath(QStringLiteral("Fixture.tifsqlite"));
    QVERIFY(QFile::copy(QStringLiteral(OSMLIN_WEATHER_FIXTURE), weatherFile));
    downloads.setView(MapDownloads::LocalMaps);
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                 {QStringLiteral("weather"), QVariant::fromValue(&weather)},
                                 {QStringLiteral("downloads"), QVariant::fromValue(&downloads)}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window && QTest::qWaitForWindowActive(window));

    auto *map = window->findChild<MapView *>();
    auto *workflow = window->findChild<QObject *>(QStringLiteral("weatherWorkflow"));
    auto *dialog = window->findChild<QObject *>(QStringLiteral("weatherForecastDialog"));
    auto *offlineNavigation = window->findChild<QObject *>(QStringLiteral("firstRunController"));
    QVERIFY(map && workflow && dialog && offlineNavigation);
    auto *layers = offlineNavigation->property("layers").value<QObject *>();
    QVERIFY(layers);
    const QPointF riga(24.159547, 56.92607);
    map->restoreMaps({QUrl::fromLocalFile(QStringLiteral(OSMLIN_TEST_MAP))}, riga, 7);
    QTRY_VERIFY(map->mapAvailable() && QLineF(map->center(), riga).length() < 0.00005);
    QSignalSpy opened(workflow, SIGNAL(offlineNavigationWeatherOpened()));
    QVERIFY(opened.isValid());

    const int startingDepth = layers->property("depth").toInt();
    QVERIFY(QMetaObject::invokeMethod(offlineNavigation, "openPage"));
    QTRY_COMPARE(layers->property("depth").toInt(), startingDepth + 1);
    auto *offlinePage = window->findChild<QObject *>(QStringLiteral("firstRunOfflineMapsPage"));
    QVERIFY(offlinePage);
    QVERIFY(QMetaObject::invokeMethod(
        offlinePage, "openWeather", Q_ARG(QUrl, QUrl::fromLocalFile(weatherFile))));
    QCOMPARE(opened.size(), 1);
    QTRY_COMPARE(layers->property("depth").toInt(), startingDepth);
    QTRY_VERIFY(dialog->property("visible").toBool());
    QTRY_VERIFY(!weather.busy());
    QVERIFY2(weather.error().isEmpty(), qPrintable(weather.error()));
    QVERIFY(QLineF(map->center(), riga).length() < 0.00005);
}

static QColor stableCenterPixel(QQuickWindow *window, const QColor &excluded = {})
{
    QSignalSpy swaps(window, &QQuickWindow::frameSwapped);
    QDeadlineTimer deadline(5000);
    QColor previous;
    int matches = 0;
    while (!deadline.hasExpired()) {
        window->update();
        if (!swaps.wait(int(deadline.remainingTime())))
            break;
        const auto pixel = WeatherTestSupport::changedMapPixel(window, excluded);
        if (pixel != previous)
            matches = 0;
        previous = pixel;
        if (pixel.isValid() && ++matches == 3)
            return pixel;
    }
    return {};
}

namespace {
struct ForecastControls
{
    QQuickWindow *window;
    QPointingDevice *touch;

    QQuickItem *find(const char *name) const
    {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    }

    bool tap(const char *name) const
    {
        auto *item = find(name);
        if (!item || !item->isVisible() || !item->isEnabled())
            return false;
        revealControl(item);
        item = find(name);
        if (!item || !item->isVisible() || !item->isEnabled())
            return false;
        return CheckedTouch::tapControl(window, touch, item);
    }
};

void verifyForecastFrame(QQuickWindow *window, const QColor &plain, const QColor &previous = {})
{
    QTRY_VERIFY_WITH_TIMEOUT(WeatherTestSupport::changedMapPixel(window, plain, previous).isValid(), 12000);
}
}

void WeatherTest::showsOfflineWeatherWithTouch()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("weather.ini")), QSettings::IniFormat);
    WeatherForecast weather(settings);
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                 {QStringLiteral("weather"), QVariant::fromValue(&weather)}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window && QTest::qWaitForWindowActive(window));
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    const QPointF riga(24.159547, 56.92607);
    map->restoreMaps({QUrl::fromLocalFile(QStringLiteral(OSMLIN_TEST_MAP))}, riga, 7);
    QTRY_VERIFY(map->mapAvailable() && QLineF(map->center(), riga).length() < 0.00005);
    QCOMPARE(weather.band(), WeatherForecast::Off);

    const auto open = window->findChild<QObject *>(QStringLiteral("weatherAction"));
    auto *dialog = window->findChild<QObject *>(QStringLiteral("weatherForecastDialog"));
    QVERIFY(open && dialog);
    const auto openDialog = [&] {
        if (!QMetaObject::invokeMethod(open, "trigger"))
            return false;
        if (!QTest::qWaitFor([dialog] { return dialog->property("opened").toBool(); }))
            return false;
        return layersReady(window);
    };
    const auto closeDialog = [&] {
        if (!QMetaObject::invokeMethod(dialog, "close"))
            return false;
        if (!QTest::qWaitFor([dialog] { return !dialog->property("visible").toBool(); }))
            return false;
        return layersReady(window);
    };
    const auto plain = stableCenterPixel(window);
    QVERIFY(plain.isValid());
    QVERIFY(openDialog());
    QVariant loaded;
    const QUrl source = QUrl::fromLocalFile(QStringLiteral(OSMLIN_WEATHER_FIXTURE));
    QVERIFY(QMetaObject::invokeMethod(dialog, "useForecast", Q_RETURN_ARG(QVariant, loaded),
                                      Q_ARG(QVariant, QVariant::fromValue(source))));
    QVERIFY(loaded.toBool());
    QTRY_VERIFY(!weather.busy());
    QVERIFY2(weather.error().isEmpty(), qPrintable(weather.error()));
    QVERIFY(layersReady(window));
    auto *stale = sceneItem(window->contentItem(), QStringLiteral("staleWeatherForecast"));
    QVERIFY(stale && stale->isVisible());
    saveScreenshot(window, QStringLiteral("phone-weather-controls.png"));
    QVERIFY(closeDialog());
    verifyForecastFrame(window, plain);
    if (QTest::currentTestFailed())
        return;
    const auto first = stableCenterPixel(window, plain);
    QVERIFY(first.isValid());
    saveScreenshot(window, QStringLiteral("phone-weather-temperature.png"));

    QVERIFY(openDialog());
    auto *touch = QTest::createTouchDevice();
    const ForecastControls controls{window, touch};
    QVERIFY(controls.tap("weatherUnit"));
    auto *unit = controls.find("weatherUnit");
    QVERIFY(unit);
    auto *unitPopup = unit->property("popup").value<QObject *>();
    QVERIFY(unitPopup);
    QTRY_VERIFY(unitPopup->property("visible").toBool());
    QTest::keyClick(window, Qt::Key_End);
    QTest::keyClick(window, Qt::Key_Return);
    QTRY_COMPARE(weather.unitChoice(WeatherForecast::Temperature), QStringLiteral("°F"));
    auto *weatherTime = controls.find("weatherTime");
    QVERIFY(weatherTime && weatherTime->isVisible());
    const auto initialTimeIndex = weatherTime->property("currentIndex");
    QVERIFY(initialTimeIndex.isValid());
    QCOMPARE(initialTimeIndex.toInt(), 0);
    const auto initialTimeText = weatherTime->property("displayText").toString();
    QVERIFY(!initialTimeText.isEmpty());
    QCOMPARE(weather.layer().time, 1742472000000LL);
    QVERIFY(controls.tap("nextForecastTime"));
    QTRY_COMPARE(weather.selectedTime(), 1);
    QCOMPARE(weather.layer().time, 1742475600000LL);
    weatherTime = controls.find("weatherTime");
    QVERIFY(weatherTime);
    const auto weatherTimeIndex = weatherTime->property("currentIndex");
    QVERIFY(weatherTimeIndex.isValid());
    QCOMPARE(weatherTimeIndex.toInt(), 1);
    const auto nextTimeText = weatherTime->property("displayText").toString();
    QVERIFY(!nextTimeText.isEmpty());
    QVERIFY(nextTimeText != initialTimeText);
    QVERIFY(closeDialog());
    verifyForecastFrame(window, plain, first);
    if (QTest::currentTestFailed())
        return;

    QVERIFY(openDialog());
    auto *opacity = controls.find("weatherOpacity");
    QVERIFY(opacity && opacity->isVisible());
    const float initialOpacity = weather.opacity();
    QVERIFY(initialOpacity <= 0.99f);
    QVERIFY(qAbs(opacity->property("value").toFloat() - initialOpacity) < 0.001f);
    revealControl(opacity);
    opacity->forceActiveFocus();
    QTRY_VERIFY(opacity->hasActiveFocus());
    QTest::keyClick(window, Qt::Key_Right);
    QTRY_VERIFY(qAbs(opacity->property("value").toFloat() - (initialOpacity + 0.01f)) < 0.001f);
    QTRY_VERIFY(qAbs(weather.opacity() - (initialOpacity + 0.01f)) < 0.001f);
    weather.setOpacity(initialOpacity);
    QTRY_VERIFY(qAbs(weather.opacity() - initialOpacity) < 0.001f);
    QTRY_VERIFY(qAbs(opacity->property("value").toFloat() - initialOpacity) < 0.001f);

    QVERIFY(controls.tap("weatherBand"));
    auto *band = controls.find("weatherBand");
    QVERIFY(band);
    auto *bandPopup = band->property("popup").value<QObject *>();
    QVERIFY(bandPopup);
    QTRY_VERIFY(bandPopup->property("visible").toBool());
    QTest::keyClick(window, Qt::Key_Home);
    QTest::keyClick(window, Qt::Key_Return);
    QTRY_COMPARE(weather.band(), WeatherForecast::Off);
    QVERIFY(closeDialog());
    QTRY_COMPARE(WeatherTestSupport::changedMapPixel(window), plain);

    QVERIFY(openDialog());
    QVERIFY(controls.tap("weatherContourBand"));
    auto *contours = controls.find("weatherContourBand");
    QVERIFY(contours);
    auto *contourPopup = contours->property("popup").value<QObject *>();
    QVERIFY(contourPopup);
    QTRY_VERIFY(contourPopup->property("visible").toBool());
    auto *off = controls.find("weatherContourOption-0");
    QVERIFY(off && off->property("checked").toBool());
    saveScreenshot(window, QStringLiteral("phone-weather-contour-menu.png"));
    QVERIFY(controls.tap("weatherContourOption-2"));
    QTRY_COMPARE(weather.contourBand(), WeatherForecast::Temperature);
    QTRY_VERIFY(!contourPopup->property("visible").toBool());
    QCOMPARE(weather.layer().band, WeatherForecast::Off);
    QCOMPARE(weather.layer().contourUnit, QStringLiteral("°F"));
    QVERIFY(weather.layer().resources);
    auto *transparency = controls.find("weatherContourTransparency");
    QVERIFY(transparency && transparency->isVisible());
    QCOMPARE(transparency->property("value").toInt(), 50);
    revealControl(transparency);
    transparency->forceActiveFocus();
    QTRY_VERIFY(transparency->hasActiveFocus());
    QTest::keyClick(window, Qt::Key_Right);
    QTRY_COMPARE(transparency->property("value").toInt(), 51);
    QVERIFY(qAbs(weather.contourOpacity() - 0.49f) < 0.001f);
    saveScreenshot(window, QStringLiteral("phone-weather-contour-controls.png"));
    QVERIFY(closeDialog());
    QTRY_VERIFY_WITH_TIMEOUT(!weather.layer().resources->getBandSettings()
                                  .value(WeatherForecast::Temperature)->contourLevels.isEmpty(), 12000);
    weather.setContourBand(WeatherForecast::Off);
    QTRY_VERIFY(!weather.layer().resources);
}
