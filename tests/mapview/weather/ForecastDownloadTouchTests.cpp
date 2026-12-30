#include <OsmAndCore/QtExtensions.h>
#include <OsmAndCore/Utilities.h>

#include "WeatherTest.h"
#include "WeatherForecastFixture.h"
#include "WeatherTestSupport.h"
#include "mapview/CheckedTouch.h"
#include "mapview/MainWindow.h"
#include "mapview/TestSupport.h"
#include "map/MapView.h"
#include "offline-maps/MapDownloads.h"
#include "weather/WeatherForecast.h"

#include <QAccessible>
#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QtTest>

using namespace MapViewTestSupport;

static void defineForecastRegions(MapDownloads &downloads)
{
    const auto boundary = [](double west, double east) {
        QList<QPoint> points;
        for (const auto &coordinate : {OsmAnd::LatLon(57.2, west), OsmAnd::LatLon(57.2, east),
                                       OsmAnd::LatLon(56.5, east), OsmAnd::LatLon(56.5, west)}) {
            const auto point = OsmAnd::Utilities::convertLatLonTo31(coordinate);
            points.append(QPoint(point.x, point.y));
        }
        return points;
    };
    downloads.setRegions({{QStringLiteral("country"), {}, QStringLiteral("Country"), {},
                           {boundary(23, 26), boundary(25, 27)}},
                          {QStringLiteral("child"), QStringLiteral("country"), QStringLiteral("Child"), {},
                           {boundary(44, 46)}}});
}

template<class Tap>
static void selectForecastSources(QQuickWindow *window, WeatherForecast &forecast, const Tap &tap)
{
    auto *sourceSheet = window->findChild<QObject *>(QStringLiteral("weatherSourceSheet"));
    QVERIFY(sourceSheet);
    QVERIFY(tap("openWeatherSource"));
    QTRY_VERIFY(sourceSheet->property("opened").toBool());
    QVERIFY(layersReady(window));
    QVERIFY(tap("selectWeatherSource-ECMWF"));
    QTRY_VERIFY(!sourceSheet->property("visible").toBool());
    QVERIFY(forecast.ecmwfSelected());
    QVERIFY(layersReady(window));
    QVERIFY(tap("openWeatherSource"));
    QTRY_VERIFY(sourceSheet->property("opened").toBool());
    QVERIFY(layersReady(window));
    QVERIFY(tap("cancelWeatherSource"));
    QTRY_VERIFY(!sourceSheet->property("visible").toBool());
    QVERIFY(forecast.ecmwfSelected());
    QVERIFY(layersReady(window));
    QVERIFY(tap("openWeatherSource"));
    QTRY_VERIFY(sourceSheet->property("opened").toBool());
    QVERIFY(layersReady(window));
    QVERIFY(tap("selectWeatherSource-GFS"));
    QTRY_VERIFY(!sourceSheet->property("visible").toBool());
    QVERIFY(!forecast.ecmwfSelected());
    QVERIFY(layersReady(window));
}

void WeatherTest::downloadsWeatherWithTouch()
{
    WeatherTestSupport::WeatherForecastFixture fixture;
    QVERIFY2(fixture.client, qPrintable(fixture.error));
    const auto &directory = fixture.directory;
    const auto &client = fixture.client;
    QSettings settings(fixture.settingsPath, QSettings::IniFormat);
    client->frames = 4;
    MapDownloads downloads(directory.filePath(QStringLiteral("maps")));
    defineForecastRegions(downloads);
    WeatherForecast forecast(settings, fixture.cachePath, client);
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                 {QStringLiteral("weather"), QVariant::fromValue(&forecast)},
                                 {QStringLiteral("downloads"), QVariant::fromValue(&downloads)}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window && QTest::qWaitForWindowActive(window));
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    const QPointF riga(24.159547, 56.92607);
    map->restoreMaps({testMap()}, riga, 7);
    QTRY_VERIFY(map->mapAvailable() && QLineF(map->center(), riga).length() < 0.00005);
    QColor plain;
    QTRY_VERIFY((plain = WeatherTestSupport::changedMapPixel(window)).isValid());
    auto *action = window->findChild<QObject *>(QStringLiteral("weatherAction"));
    auto *dialog = window->findChild<QObject *>(QStringLiteral("weatherForecastDialog"));
    QVERIFY(action && dialog && QMetaObject::invokeMethod(action, "trigger"));
    QTRY_VERIFY(dialog->property("opened").toBool());
    QVERIFY(layersReady(window));
    auto *content = sceneItem(window->contentItem(), QStringLiteral("weatherDialogContent"));
    QVERIFY(content);
    QTRY_VERIFY(content->width() > 0);
    QVERIFY(dialog->property("leftPadding").toReal() >= 8);
    QVERIFY(dialog->property("rightPadding").toReal() >= 8);
    auto *touch = QTest::createTouchDevice();
    const auto tap = [&](const char *name) {
        auto *item = sceneItem(window->contentItem(), QString::fromLatin1(name));
        return item && item->isVisible() && item->isEnabled()
            && CheckedTouch::tapControl(window, touch, item);
    };
    selectForecastSources(window, forecast, tap);
    if (QTest::currentTestFailed())
        return;
    QVERIFY(!forecast.openForecast(QUrl::fromLocalFile(directory.filePath(QStringLiteral("missing.tifsqlite"))), false));
    auto *error = window->findChild<QObject *>(QStringLiteral("weatherForecastError"));
    QVERIFY(error);
    QTRY_VERIFY(error->property("visible").toBool());
    auto *accessibleError = QAccessible::queryAccessibleInterface(error);
    QVERIFY(accessibleError);
    QCOMPARE(accessibleError->role(), QAccessible::AlertMessage);
    QCOMPARE(accessibleError->text(QAccessible::Name), forecast.error());
    auto *button = sceneItem(window->contentItem(), QStringLiteral("downloadRegionalWeatherForecast"));
    QVERIFY(button && button->isVisible());
    QCOMPARE(button->property("text").toString(), QStringLiteral("Download for Country"));
    QVERIFY(tap("downloadRegionalWeatherForecast"));
    QTRY_COMPARE(forecast.times().size(), 2);
    QVERIFY2(forecast.error().isEmpty(), qPrintable(forecast.error()));
    QTRY_VERIFY(!error->property("visible").toBool());
    const auto urls = client->urlsSnapshot();
    QCOMPARE(urls.size(), 146);
    const QSet<QUrl> unique(urls.cbegin(), urls.cend());
    QCOMPARE(unique.size(), urls.size());
    QSet<QString> tiles;
    for (const auto &url : urls)
        tiles.insert(url.fileName());
    QCOMPARE(tiles, (QSet<QString>{QStringLiteral("4_9_11.tiff.gz"), QStringLiteral("4_10_11.tiff.gz")}));
    QCOMPARE(forecast.downloadedRegion(), QStringLiteral("country"));
    QTRY_VERIFY(!forecast.busy());
    auto *interval = sceneItem(window->contentItem(), QStringLiteral("weatherUpdateInterval"));
    QTRY_VERIFY(interval && interval->isVisible() && interval->isEnabled());
    window->grabWindow();
    QVERIFY(tap("weatherUpdateInterval"));
    interval = sceneItem(window->contentItem(), QStringLiteral("weatherUpdateInterval"));
    QVERIFY(interval);
    auto *intervalPopup = interval->property("popup").value<QObject *>();
    QVERIFY(intervalPopup);
    QTRY_VERIFY(intervalPopup->property("visible").toBool());
    QCOMPARE(interval->property("count").toInt(), 4);
    QTest::keyClick(window, Qt::Key_End);
    QTest::keyClick(window, Qt::Key_Return);
    QTRY_COMPARE(forecast.updateInterval(), WeatherForecast::Weekly);
    auto *wifiOnly = sceneItem(window->contentItem(), QStringLiteral("weatherWifiOnly"));
    QTRY_VERIFY(wifiOnly && wifiOnly->isVisible() && wifiOnly->isEnabled()
                && wifiOnly->width() > 0 && wifiOnly->height() > 0);
    window->grabWindow();
    QVERIFY(tap("weatherWifiOnly"));
    QTRY_VERIFY(forecast.wifiOnly());
    auto *summary = sceneItem(window->contentItem(), QStringLiteral("weatherDownloadSummary"));
    QVERIFY(summary && summary->isVisible());
    saveScreenshot(window, QStringLiteral("phone-downloaded-weather.png"));
    QVERIFY(QMetaObject::invokeMethod(dialog, "close"));
    QTRY_VERIFY(!dialog->property("visible").toBool());
    QVERIFY(layersReady(window));
    QTRY_VERIFY_WITH_TIMEOUT(WeatherTestSupport::changedMapPixel(window, plain).isValid(), 12000);

    QVERIFY(QMetaObject::invokeMethod(action, "trigger"));
    QTRY_VERIFY(dialog->property("opened").toBool());
    auto *remove = window->findChild<QObject *>(QStringLiteral("removeWeatherForecast"));
    auto *confirm = window->findChild<QObject *>(QStringLiteral("confirmRemoveWeatherForecast"));
    QVERIFY(remove && confirm);
    const auto path = settings.value(QStringLiteral("weather/file")).toString();
    QVERIFY(QFileInfo::exists(path));
    QVERIFY(QMetaObject::invokeMethod(remove, "clicked"));
    QTRY_VERIFY(confirm->property("opened").toBool());
    QVERIFY(QMetaObject::invokeMethod(confirm, "reject"));
    QCOMPARE(forecast.downloadedRegion(), QStringLiteral("country"));
    QVERIFY(QFileInfo::exists(path));
    QVERIFY(QMetaObject::invokeMethod(remove, "clicked"));
    QTRY_VERIFY(confirm->property("opened").toBool());
    QVERIFY(QMetaObject::invokeMethod(confirm, "accept"));
    QVERIFY(forecast.downloadedRegion().isEmpty());
    QVERIFY(forecast.installedRegions().isEmpty());
    QVERIFY(!QFileInfo::exists(path));
}
