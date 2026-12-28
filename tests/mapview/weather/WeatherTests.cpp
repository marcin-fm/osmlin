#include <OsmAndCore/QtExtensions.h>

#include "WeatherTest.h"
#include "mapview/CheckedTouch.h"
#include "mapview/MainWindow.h"
#include "mapview/TestSupport.h"
#include "mapview/weather/WeatherForecastFixture.h"
#include "mapview/weather/WeatherTestSupport.h"
#include "map/MapView.h"
#include "weather/WeatherForecast.h"
#include "weather/WeatherPlayback.h"
#include "settings/ApplicationProfiles.h"
#include "fixtures/MapDownloadFixtures.h"
#include "offline-maps/MapDownloads.h"

#include <QByteArray>
#include <QAccessible>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QScopeGuard>
#include <QSettings>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QTimeZone>
#include <QTcpServer>
#include <QTcpSocket>
#include <QtTest>

#include <OsmAndCore/IQueryController.h>
#include <OsmAndCore/Map/GeoTileObjectsProvider.h>
#include <OsmAndCore/SimpleQueryController.h>
#include <OsmAndCore/Map/GeoBandSettings.h>
#include <OsmAndCore/Map/WeatherTileResourceProvider.h>
#include <OsmAndCore/Map/WeatherTileResourcesManager.h>
#include <OsmAndCore/Utilities.h>
#include <future>

using namespace MapViewTestSupport;
using WeatherTestSupport::installedRegionsKey;
using WeatherTestSupport::markWeatherRegionsStale;

namespace {

class CountingWeatherClient final : public OsmAnd::IWebClient
{
public:
    QByteArray downloadData(const QString &, DataRequest &, const QString &) const override
    { ++calls; return {}; }
    QString downloadString(const QString &, DataRequest &) const override
    { ++calls; return {}; }
    long long downloadFile(const QString &, const QString &, long long, DataRequest &) const override
    { ++calls; return -1; }
    mutable std::atomic_int calls{0};
};

// Ignores the supplied URL: a regression can only connect to this local sentinel.
class LoopbackWeatherClient final : public OsmAnd::IWebClient
{
public:
    explicit LoopbackWeatherClient(quint16 port) : port(port) {}
    QByteArray downloadData(const QString &, DataRequest &, const QString &) const override { return {}; }
    QString downloadString(const QString &, DataRequest &) const override { return {}; }
    long long downloadFile(const QString &, const QString &, long long, DataRequest &) const override
    {
        QTcpSocket socket;
        socket.connectToHost(QHostAddress::LocalHost, port);
        if (socket.waitForConnected(2000))
            ++connections;
        return -1;
    }
    const quint16 port;
    mutable int connections = 0;
};

}

void WeatherTest::importedWeatherContourNetworkBoundary()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("weather.ini")), QSettings::IniFormat);
    const auto client = std::make_shared<CountingWeatherClient>();
    WeatherForecast weather(settings, {}, client);
    QVERIFY(weather.openForecast(QUrl::fromLocalFile(QStringLiteral(OSMLIN_WEATHER_FIXTURE)), false));
    QTRY_VERIFY(!weather.busy());
    QVERIFY2(weather.error().isEmpty(), qPrintable(weather.error()));
    weather.setContourBand(WeatherForecast::Temperature);
    const auto layer = weather.layer();
    QVERIFY(layer.resources);
    // Exercise the imported manager's opt-out itself with a non-local request.
    // Enabling network access for the same missing tile is the positive control.
    OsmAnd::WeatherTileResourcesManager::TileRequest request;
    request.weatherType = OsmAnd::WeatherType::Contour;
    request.dateTimeFirst = layer.time;
    request.zoom = layer.resources->getGeoTileZoom();
    request.tileId = OsmAnd::TileId::fromXY(0, 0);
    request.bands = {WeatherForecast::Temperature};
    request.localData = false;
    request.cacheOnly = false;
    QVERIFY(!layer.resources->networkAccessAllowed);
    for (const bool networkAllowed : {false, true}) {
        layer.resources->networkAccessAllowed = networkAllowed;
        int callbacks = 0;
        layer.resources->obtainData(request, [&](bool, const auto &, const auto &) { ++callbacks; });
        QCOMPARE(callbacks, 1);
        QCOMPARE(client->calls.load(), networkAllowed ? 1 : 0);
    }
    client->calls.store(0);
    // Test the production provider's localData independently of the manager's
    // network opt-out, then use a non-local provider as a positive control.
    // Fresh providers avoid retaining the first request's missing-tile result.
    layer.resources->networkAccessAllowed = true;
    for (const bool localData : {true, false}) {
        const auto contours = localData ? layer.createContourProvider()
            : std::make_shared<OsmAnd::GeoTileObjectsProvider>(
                  layer.resources, layer.time, WeatherForecast::Temperature, false);
        OsmAnd::GeoTileObjectsProvider::Request tile;
        tile.zoom = contours->getMinZoom();
        tile.tileId = OsmAnd::TileId::fromXY(0, 0);
        tile.queryController = std::make_shared<OsmAnd::SimpleQueryController>();
        std::shared_ptr<OsmAnd::IMapDataProvider::Data> data;
        QVERIFY(!contours->obtainData(tile, data));
        QVERIFY(!data);
        QCOMPARE(client->calls.load(), localData ? 0 : 1);
    }
}

void WeatherTest::webClientReplyLifetimeLoopback()
{
    QTcpServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    connect(&server, &QTcpServer::newConnection, &server, [&server] {
        while (auto *socket = server.nextPendingConnection()) {
            connect(socket, &QTcpSocket::readyRead, socket, [socket] {
                const QByteArray request = socket->readAll();
                if (!request.contains("\r\n\r\n"))
                    return;
                const bool head = request.startsWith("HEAD ");
                const QByteArray body = QByteArray::fromHex("636166c3a9");
                socket->write("HTTP/1.1 200 OK\r\nContent-Type: text/plain; charset=utf-8\r\n"
                              "Accept-Ranges: bytes\r\nContent-Length: 5\r\nConnection: close\r\n\r\n");
                if (!head)
                    socket->write(body);
                socket->disconnectFromHost();
            });
        }
    });
    const QString url = QStringLiteral("http://127.0.0.1:%1/test").arg(server.serverPort());
    auto future = std::async(std::launch::async, [url] {
        OsmAnd::WebClient client;
        for (int i = 0; i < 40; ++i) {
            OsmAnd::IWebClient::DataRequest request;
            if (client.downloadString(url, request) != QString::fromUtf8("caf\xc3\xa9")
                || !request.requestResult || !request.requestResult->isSuccessful())
                return false;
            const auto result = std::dynamic_pointer_cast<const OsmAnd::IWebClient::IHttpRequestResult>(request.requestResult);
            if (!result || result->getHttpStatusCode() != 200)
                return false;
        }
        return true;
    });
    QTRY_VERIFY_WITH_TIMEOUT(future.wait_for(std::chrono::milliseconds(0)) == std::future_status::ready, 30000);
    QVERIFY(future.get());
}

void WeatherTest::downloadsWeatherForecast()
{
    WeatherTestSupport::WeatherForecastFixture fixture;
    QVERIFY2(fixture.client, qPrintable(fixture.error));
    QSettings settings(fixture.settingsPath, QSettings::IniFormat);
    const QPointF riga(24.159547, 56.92607);
    QString path;
    QDateTime selected;
    {
        WeatherForecast forecast(settings, fixture.cachePath, fixture.client);
        QVERIFY(!forecast.downloadAt({181, 56}, false));
        QVERIFY(!forecast.error().isEmpty());
        QVERIFY(forecast.downloadAt(riga, false));
        QVERIFY(forecast.downloading());
        QVERIFY(!forecast.downloadAt(riga, true));
        QTRY_VERIFY(!forecast.busy());
        QVERIFY2(forecast.error().isEmpty(), qPrintable(forecast.error()));
        QCOMPARE(forecast.title(), QStringLiteral("GFS forecast"));
        QCOMPARE(forecast.times().size(), 2);
        QVERIFY(forecast.downloadSummary().contains(QStringLiteral("73")));
        const auto urls = fixture.client->urlsSnapshot();
        QCOMPARE(urls.size(), 73);
        for (const auto &url : urls) {
            QCOMPARE(url.scheme(), QStringLiteral("https"));
            QCOMPARE(url.host(), QStringLiteral("osmand.net"));
            QVERIFY(url.path().startsWith(QStringLiteral("/weather/gfs/tiff/")));
            QVERIFY(url.path().endsWith(QStringLiteral("/4_9_11.tiff.gz")));
        }
        QCOMPARE(urls.at(0).path().section(u'/', 4, 4),
                 OsmAnd::Utilities::getDateTimeString(forecast.times().constFirst().toDateTime().toMSecsSinceEpoch()));
        path = settings.value(QStringLiteral("weather/file")).toString();
        QVERIFY(QFileInfo::exists(path));
        forecast.setSelectedTime(0);
        selected = forecast.times().at(forecast.selectedTime()).toDateTime();

        fixture.client->clearUrls();
        fixture.client->frames = 0;
        QVERIFY(forecast.downloadAt(riga, true));
        QTRY_VERIFY(!forecast.busy());
        QVERIFY(!forecast.error().isEmpty());
        const auto ecmwfUrls = fixture.client->urlsSnapshot();
        QVERIFY(ecmwfUrls.size() >= 55 && ecmwfUrls.size() <= 57);
        QVERIFY(ecmwfUrls.constFirst().path().startsWith(QStringLiteral("/weather/ecmwf/tiff/")));
        const QSet<QUrl> unique(ecmwfUrls.cbegin(), ecmwfUrls.cend());
        QCOMPARE(unique.size(), ecmwfUrls.size());
        QCOMPARE(settings.value(QStringLiteral("weather/file")).toString(), path);
        QCOMPARE(forecast.times().at(forecast.selectedTime()).toDateTime(), selected);

        fixture.client->waitForCancel = true;
        QVERIFY(forecast.downloadAt(riga, true));
        QTRY_VERIFY(fixture.client->waiting.load());
        forecast.cancelDownload();
        QTRY_VERIFY(!forecast.busy());
        QVERIFY(forecast.error().isEmpty());
        QCOMPARE(QDir(fixture.cachePath).entryList(QDir::Files), QStringList{QFileInfo(path).fileName()});
    }
    WeatherForecast restored(settings, fixture.cachePath, fixture.client);
    QTRY_VERIFY(!restored.busy());
    QCOMPARE(restored.title(), QStringLiteral("GFS forecast"));
    QCOMPARE(restored.times().at(restored.selectedTime()).toDateTime(), selected);
    QVERIFY(!restored.downloadSummary().isEmpty());
    restored.clear();
    QVERIFY(restored.title().isEmpty());
    QVERIFY(!QFileInfo::exists(path));
}

void WeatherTest::retriesWeatherForecastAfterCancellation()
{
    WeatherTestSupport::WeatherForecastFixture fixture;
    QVERIFY2(fixture.client, qPrintable(fixture.error));
    QSettings settings(fixture.settingsPath, QSettings::IniFormat);
    const QPointF riga(24.159547, 56.92607);
    WeatherForecast forecast(settings, fixture.cachePath, fixture.client);

    fixture.client->waitForCancel = true;
    QVERIFY(forecast.downloadAt(riga, false));
    QTRY_VERIFY(fixture.client->waiting.load());
    forecast.cancelDownload();
    QTRY_VERIFY(fixture.client->cancellationObserved.load());
    QTRY_VERIFY(!forecast.busy());
    QVERIFY(forecast.error().isEmpty());
    QVERIFY(forecast.times().isEmpty());

    fixture.client->clearUrls();
    fixture.client->waitForCancel = false;
    fixture.client->waiting.store(false);
    fixture.client->cancellationObserved.store(false);
    QVERIFY(forecast.downloadAt(riga, false));
    QTRY_VERIFY(!forecast.busy());
    QVERIFY2(forecast.error().isEmpty(), qPrintable(forecast.error()));
    QCOMPARE(forecast.times().size(), 2);
    const auto times = forecast.times();
    QCOMPARE(times.first().toDateTime().secsTo(times.last().toDateTime()), 3600);
    const auto retryUrls = fixture.client->urlsSnapshot();
    QCOMPARE(retryUrls.size(), 73);
    QCOMPARE(retryUrls.constFirst().host(), QStringLiteral("osmand.net"));
    QVERIFY(retryUrls.constFirst().path().startsWith(QStringLiteral("/weather/gfs/tiff/")));
    QCOMPARE(retryUrls.first().path().section(u'/', 4, 4),
             OsmAnd::Utilities::getDateTimeString(times.first().toDateTime().toMSecsSinceEpoch()));
}

void WeatherTest::weatherFramesRequireCompleteCoverage()
{
    WeatherTestSupport::WeatherForecastFixture fixture;
    QVERIFY2(fixture.client, qPrintable(fixture.error));
    QSettings settings(fixture.settingsPath, QSettings::IniFormat);
    // Two distant tiles: first frame succeeds for both; the next for one only.
    fixture.client->frames = 3;
    WeatherForecast forecast(settings, fixture.cachePath, fixture.client);
    QVERIFY(forecast.downloadRegion(QStringLiteral("region"),
                                   {QRectF(24, 56.8, .1, .1), QRectF(-100, 40, .1, .1)}, false));
    QTRY_VERIFY(!forecast.busy());
    QVERIFY2(forecast.error().isEmpty(), qPrintable(forecast.error()));
    QCOMPARE(forecast.times().size(), 1);
    QVERIFY(!forecast.downloadSummary().isEmpty());
}

void WeatherTest::weatherRegionBounds()
{
    const QTemporaryDir directory;
    MapDownloads maps(directory.path());
    const auto polygon = [](double west, double south, double east, double north) {
        QList<QPoint> points;
        for (const auto &coordinate : {QPointF(west, north), QPointF(east, north),
                                       QPointF(east, south), QPointF(west, south)}) {
            const auto point = OsmAnd::Utilities::convertLatLonTo31({coordinate.y(), coordinate.x()});
            points.append(QPoint(point.x, point.y));
        }
        return points;
    };
    maps.setRegions({
        {QStringLiteral("parent"), {}, QStringLiteral("Parent"), {}, {polygon(20, 50, 25, 55)}},
        {QStringLiteral("inside"), QStringLiteral("parent"), {}, {}, {polygon(21, 51, 22, 52)}},
        {QStringLiteral("outside"), QStringLiteral("parent"), {}, {}, {polygon(30, 60, 31, 61)}},
        {QStringLiteral("grandchild"), QStringLiteral("inside"), {}, {}, {polygon(-100, 40, -99, 41)}},
        {QStringLiteral("unrelated"), {}, {}, {}, {polygon(-110, 40, -109, 41)}},
        {QStringLiteral("tied"), {}, {}, {}, {polygon(21, 51, 22, 52)}}
    });
    const auto region = maps.weatherRegionAt(QPointF(24, 54));
    QCOMPARE(region.value(QStringLiteral("id")).toString(), QStringLiteral("parent"));
    const auto bounds = region.value(QStringLiteral("bounds")).toList();
    QCOMPARE(bounds.size(), 3);
    QVERIFY(bounds.at(0).toRectF().contains(QPointF(24, 54)));
    QVERIFY(bounds.at(1).toRectF().contains(QPointF(30.5, 60.5)));
    QVERIFY(bounds.at(2).toRectF().contains(QPointF(-99.5, 40.5)));

    // Prefer the smallest containing polygon, keeping catalog order on ties.
    const auto nested = maps.weatherRegionAt(QPointF(21.5, 51.5));
    QCOMPARE(nested.value(QStringLiteral("id")).toString(), QStringLiteral("inside"));
    const auto nestedBounds = nested.value(QStringLiteral("bounds")).toList();
    QCOMPARE(nestedBounds.size(), 2);
    QVERIFY(nestedBounds.first().toRectF().contains(QPointF(21.5, 51.5)));
    QVERIFY(nestedBounds.last().toRectF().contains(QPointF(-99.5, 40.5)));
    QVERIFY(maps.weatherRegionAt(QPointF(384, 54)).isEmpty());
    QVERIFY(maps.weatherRegionAt(QPointF(qQNaN(), 54)).isEmpty());
}

void WeatherTest::weatherRealRegionManifest()
{
    const auto regionsFile = qEnvironmentVariable("OSMLIN_REGIONS_FILE");
    if (!QFileInfo::exists(regionsFile))
        QSKIP("Set OSMLIN_REGIONS_FILE to a real OsmAnd regions.ocbf fixture");
    WeatherTestSupport::WeatherForecastFixture fixture(QStringLiteral("settings.ini"));
    QVERIFY2(fixture.client, qPrintable(fixture.error));
    MapDownloads maps(fixture.directory.path());
    const auto region = maps.weatherRegionAt(QPointF(24.159547, 56.92607));
    const auto id = region.value(QStringLiteral("id")).toString();
    QVERIFY2(id.contains(QStringLiteral("latvia"), Qt::CaseInsensitive), qPrintable(id));
    const auto bounds = region.value(QStringLiteral("bounds")).toList();
    QVERIFY(!bounds.isEmpty());
    QSet<QString> expectedTiles;
    for (const auto &value : bounds) {
        const auto rect = value.toRectF();
        const auto tiles = OsmAnd::WeatherTileResourcesManager::generateGeoTileIds(
            {rect.bottom(), rect.left()}, {rect.top(), rect.right()}, OsmAnd::ZoomLevel4);
        for (const auto tile : tiles)
            expectedTiles.insert(QStringLiteral("4_%1_%2.tiff.gz").arg(tile.x).arg(15 - tile.y));
    }
    QVERIFY(!expectedTiles.isEmpty());
    QSettings settings(fixture.settingsPath, QSettings::IniFormat);
    fixture.client->frames = expectedTiles.size() * 2;
    WeatherForecast forecast(settings, fixture.cachePath, fixture.client);
    QVERIFY(forecast.downloadRegion(id, bounds, false, region.value(QStringLiteral("title")).toString()));
    QTRY_VERIFY_WITH_TIMEOUT(!forecast.busy(), 30000);
    QVERIFY2(forecast.error().isEmpty(), qPrintable(forecast.error()));
    QCOMPARE(forecast.times().size(), 2);
    const auto urls = fixture.client->urlsSnapshot();
    const QSet<QUrl> unique(urls.cbegin(), urls.cend());
    QCOMPARE(unique.size(), urls.size());
    QCOMPARE(urls.size(), 73 * expectedTiles.size());
    QSet<QString> actualTiles;
    for (const auto &url : urls)
        actualTiles.insert(url.fileName());
    QCOMPARE(actualTiles, expectedTiles);
    const auto manifest = settings.value(installedRegionsKey).toMap().value(id).toMap();
    QCOMPARE(manifest.value(QStringLiteral("bounds")).toList(), bounds);
    QVERIFY(QFileInfo::exists(manifest.value(QStringLiteral("path")).toString()));
}

void WeatherTest::downloadsWeatherWithTouch()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("weather.ini")), QSettings::IniFormat);
    const auto archive = WeatherTestSupport::forecastTileArchive();
    QVERIFY(!archive.isEmpty());
    const auto client = std::make_shared<FixtureForecastClient>(archive);
    client->frames = 4;
    MapDownloads downloads(directory.filePath(QStringLiteral("maps")));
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
    WeatherForecast forecast(settings, directory.filePath(QStringLiteral("forecast")), client);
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
    auto *touch = QTest::createTouchDevice();
    const auto tap = [&](const char *name) {
        auto *item = sceneItem(window->contentItem(), QString::fromLatin1(name));
        return item && item->isVisible() && item->isEnabled()
            && CheckedTouch::tapControl(window, touch, item);
    };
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

void WeatherTest::managesOfflineWeatherForecast()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("weather.ini")), QSettings::IniFormat);
    const auto source = QUrl::fromLocalFile(QStringLiteral(OSMLIN_WEATHER_FIXTURE));
    const auto invalid = directory.filePath(QStringLiteral("invalid.tifsqlite"));
    {
        QFile file(invalid);
        QVERIFY(file.open(QIODevice::WriteOnly));
        QCOMPARE(file.write("Not a weather database."), 23);
    }

    {
        WeatherForecast weather(settings);
        QVERIFY(!weather.openForecast(QUrl(QStringLiteral("https://example.test/forecast.tifsqlite")), false));
        QVERIFY(!weather.error().isEmpty());
        QVERIFY(weather.openForecast(source, false));
        QVERIFY(!weather.openForecast(source, true));
        QTRY_VERIFY(!weather.busy());
        QVERIFY2(weather.error().isEmpty(), qPrintable(weather.error()));
        QCOMPARE(weather.times().size(), 2);
        QVERIFY(weather.stale());
        QCOMPARE(weather.band(), WeatherForecast::Temperature);
        QCOMPARE(weather.availableUnits(WeatherForecast::Clouds), QStringList{QStringLiteral("%")});
        QCOMPARE(weather.availableUnits(WeatherForecast::Temperature), (QStringList{QStringLiteral("°C"), QStringLiteral("°F")}));
        QCOMPARE(weather.availableUnits(WeatherForecast::Pressure), (QStringList{QStringLiteral("hPa"), QStringLiteral("mmHg"), QStringLiteral("inHg")}));
        QCOMPARE(weather.availableUnits(WeatherForecast::Wind), (QStringList{QStringLiteral("m/s"), QStringLiteral("km/h"), QStringLiteral("mph"), QStringLiteral("kn")}));
        QCOMPARE(weather.availableUnits(WeatherForecast::Precipitation), (QStringList{QStringLiteral("mm"), QStringLiteral("in")}));
        QVERIFY(weather.availableUnits(WeatherForecast::Off).isEmpty());
        QVERIFY(!weather.setUnitChoice(WeatherForecast::Temperature, QStringLiteral("mph")));
        QVERIFY(weather.setUnitChoice(WeatherForecast::Temperature, QStringLiteral("°F")));
        QVERIFY(!weather.setUnitChoice(WeatherForecast::Temperature, QStringLiteral("mph")));
        QCOMPARE(weather.unitChoice(WeatherForecast::Temperature), QStringLiteral("°F"));
        QCOMPARE(weather.layer().resources->getBandSettings().value(WeatherForecast::Temperature)->unit, QStringLiteral("°F"));
        QCOMPARE(weather.layer().resources->getConvertedBandValue(WeatherForecast::Temperature, 0), 32.0);
        QVERIFY(weather.setUnitChoice(WeatherForecast::Wind, QStringLiteral("kn")));
        QCOMPARE(weather.unitChoice(WeatherForecast::Wind), QStringLiteral("kn"));
        QCOMPARE(weather.layer().time, 1742472000000LL);
        weather.setSelectedTime(1);
        weather.setSelectedTime(7);
        QCOMPARE(weather.layer().time, 1742475600000LL);

        QVERIFY(weather.openForecast(QUrl::fromLocalFile(invalid), false));
        QTRY_VERIFY(!weather.busy());
        QVERIFY(!weather.error().isEmpty());
        QCOMPARE(weather.layer().time, 1742475600000LL);
        weather.setBand(WeatherForecast::Off);
        QVERIFY(!weather.layer().resources);
    }

    WeatherForecast restored(settings);
    QTRY_VERIFY(!restored.busy());
    QVERIFY2(restored.error().isEmpty(), qPrintable(restored.error()));
    QCOMPARE(restored.times().size(), 2);
    QCOMPARE(restored.selectedTime(), 1);
    QCOMPARE(restored.band(), WeatherForecast::Off);
    QCOMPARE(restored.unitChoice(WeatherForecast::Temperature), QStringLiteral("°F"));
    QCOMPARE(restored.unitChoice(WeatherForecast::Wind), QStringLiteral("kn"));
    QVERIFY(restored.setUnitChoice(WeatherForecast::Wind, QStringLiteral("auto")));
    QCOMPARE(restored.unitChoice(WeatherForecast::Wind), QStringLiteral("auto"));
    restored.setBand(WeatherForecast::Temperature);
    QCOMPARE(restored.layer().time, 1742475600000LL);
    restored.clear();
    QVERIFY(restored.title().isEmpty() && restored.times().isEmpty());
    QVERIFY(!restored.stale());
    QVERIFY(!settings.contains(QStringLiteral("weather/file")));
}

namespace {
struct ImportedWeather
{
    QTemporaryDir directory;
    QSettings settings{directory.filePath(QStringLiteral("weather.ini")), QSettings::IniFormat};
    WeatherForecast weather{settings};
    WeatherForecast::Layer layer;
    OsmAnd::WeatherTileResourcesManager::TileRequest request;

    void open()
    {
        QVERIFY(directory.isValid());
        QVERIFY(weather.openForecast(QUrl::fromLocalFile(QStringLiteral(OSMLIN_WEATHER_FIXTURE)), false));
        QTRY_VERIFY(!weather.busy());
        QVERIFY2(weather.error().isEmpty(), qPrintable(weather.error()));
        layer = weather.layer();
        QVERIFY(layer.resources);
        QVERIFY(!layer.resources->networkAccessAllowed);
        request.weatherType = OsmAnd::WeatherType::Contour;
        request.dateTimeFirst = layer.time;
        request.zoom = layer.resources->getGeoTileZoom();
        request.tileId = OsmAnd::TileId::fromXY(0, 0);
        request.bands = {WeatherForecast::Temperature};
    }
};
}

void WeatherTest::preservesWeatherTileRequestCachePolicy()
{
    using Manager = OsmAnd::WeatherTileResourcesManager;
    ImportedWeather imported;
    auto &request = imported.request;
    request.localData = true;
    request.cacheOnly = true;
    Manager::TileRequest copied;
    copied.localData = false;
    copied.cacheOnly = false;
    Manager::TileRequest::copy(copied, request);
    QVERIFY(copied.localData);
    QVERIFY(copied.cacheOnly);

    const Manager::TileRequest defaults;
    QVERIFY(!defaults.localData);
    QVERIFY(!defaults.cacheOnly);
    const OsmAnd::WeatherTileResourceProvider::TileRequest providerDefaults;
    QVERIFY(!providerDefaults.localData);
    QVERIFY(!providerDefaults.cacheOnly);

    imported.open();
    if (QTest::currentTestFailed())
        return;
    const auto &layer = imported.layer;
    for (const bool cacheOnly : {true, false}) {
        request.cacheOnly = cacheOnly;
        const auto cloned = request.clone();
        QVERIFY(cloned->localData);
        QCOMPARE(cloned->cacheOnly, cacheOnly);

        int calls = 0;
        bool succeeded = false;
        std::shared_ptr<Manager::Data> data;
        layer.resources->obtainData(*cloned, [&](bool success, const auto &tile, const auto &) {
            ++calls;
            succeeded = success;
            data = tile;
        });
        QCOMPARE(calls, 1);
        // A cache probe can succeed without data; a regular fetch must report a missing tile.
        QCOMPARE(succeeded, cacheOnly);
        QVERIFY(!data);
    }
}

void WeatherTest::checksOnlineTileCacheProbes()
{
    using Manager = OsmAnd::WeatherTileResourcesManager;
    ImportedWeather imported;
    imported.open();
    if (QTest::currentTestFailed())
        return;
    const auto &layer = imported.layer;
    auto &request = imported.request;
    // Exercise the cache policy independently of the imported manager's
    // networkAccessAllowed guard. The non-cache request is a positive control.
    const auto client = std::make_shared<CountingWeatherClient>();
    auto online = std::make_shared<Manager>(layer.resources->getBandSettings(),
                                            imported.directory.path(), QString{}, 256, 1.0f, client);
    online->networkAccessAllowed = true;
    request.localData = false;
    for (const bool cacheOnly : {true, false}) {
        request.cacheOnly = cacheOnly;
        int callbacks = 0;
        bool succeeded = false;
        std::shared_ptr<Manager::Data> data;
        online->obtainData(request, [&](bool success, const auto &tile, const auto &) {
            ++callbacks;
            succeeded = success;
            data = tile;
        });
        QCOMPARE(callbacks, 1);
        QCOMPARE(succeeded, cacheOnly);
        QVERIFY(!data);
        QCOMPARE(client->calls.load(), cacheOnly ? 0 : 1);
    }
}

void WeatherTest::checksAsyncTileCacheProbes()
{
    using Manager = OsmAnd::WeatherTileResourcesManager;
    ImportedWeather imported;
    imported.open();
    if (QTest::currentTestFailed())
        return;
    const auto &layer = imported.layer;
    auto &request = imported.request;
    request.localData = false;
    struct AsyncFixture {
        QTemporaryDir directory;
        std::shared_ptr<CountingWeatherClient> client = std::make_shared<CountingWeatherClient>();
        std::shared_ptr<Manager> manager;
    };
    struct AsyncResult {
        std::atomic_bool completed{false};
        std::atomic_bool succeeded{false};
    };
    const auto fixture = std::make_shared<AsyncFixture>();
    QVERIFY(fixture->directory.isValid());
    fixture->manager = std::make_shared<Manager>(layer.resources->getBandSettings(),
                                                  fixture->directory.path(), QString{}, 256, 1.0f,
                                                  fixture->client);
    fixture->manager->networkAccessAllowed = true;
    std::weak_ptr<int> taskLifetime;
    const auto retainOnTimeout = qScopeGuard([&] {
        if (!taskLifetime.expired()) {
            // The task may still use the provider's raw owner and cache after
            // a timeout. Keep them alive rather than destroying them mid-task.
            static auto *pending = new QList<std::shared_ptr<AsyncFixture>>;
            pending->append(fixture);
        }
    });
    for (const bool cacheOnly : {true, false}) {
        request.cacheOnly = cacheOnly;
        const auto result = std::make_shared<AsyncResult>();
        auto token = std::make_shared<int>(0);
        taskLifetime = token;
        fixture->manager->obtainDataAsync(request, [result, token](bool success, const auto &, const auto &) {
            result->succeeded.store(success);
            result->completed.store(true);
        });
        token.reset();
        // The callback runs inside the task; its captured token is released
        // only after run() returns and the auto-deleting task is destroyed.
        QTRY_VERIFY(taskLifetime.expired());
        QVERIFY(result->completed.load());
        QCOMPARE(result->succeeded.load(), cacheOnly);
        QCOMPARE(fixture->client->calls.load(), cacheOnly ? 0 : 1);
    }
}

void WeatherTest::guardsWeatherDownloads()
{
    using Manager = OsmAnd::WeatherTileResourcesManager;
    ImportedWeather imported;
    imported.open();
    if (QTest::currentTestFailed())
        return;
    const auto &layer = imported.layer;
    QTemporaryDir downloadDirectory;
    QVERIFY(downloadDirectory.isValid());
    QTcpServer sentinel;
    QVERIFY(sentinel.listen(QHostAddress::LocalHost));
    auto loopbackClient = std::make_shared<LoopbackWeatherClient>(sentinel.serverPort());
    auto manager = std::make_shared<Manager>(layer.resources->getBandSettings(),
                                             downloadDirectory.path(), QString{}, 256, 1.0f, loopbackClient);
    Manager::DownloadGeoTileRequest download;
    download.dateTime = layer.time;
    download.topLeft = {0, 0};
    download.bottomRight = {0, 0};
    download.forceDownload = true;
    download.localData = false;
    manager->networkAccessAllowed = false;
    int calls = 0;
    manager->downloadGeoTiles(download, [&](bool, uint64_t, uint64_t, const auto &) { ++calls; });
    QCOMPARE(calls, 1);
    QCOMPARE(loopbackClient->connections, 0);
    QVERIFY(!sentinel.hasPendingConnections());
    manager->networkAccessAllowed = true;
    manager->downloadGeoTiles(download, [&](bool, uint64_t, uint64_t, const auto &) { ++calls; });
    QCOMPARE(calls, 2);
    QCOMPARE(loopbackClient->connections, 1);
    QVERIFY(sentinel.waitForNewConnection(2000));

    QVERIFY(QDir().mkpath(downloadDirectory.filePath(QStringLiteral("provider"))));
    OsmAnd::WeatherTileResourceProvider provider(layer.resources->getBandSettings(),
                                                downloadDirectory.filePath(QStringLiteral("provider")),
                                                QString{}, 256, 1.0f, loopbackClient);
    OsmAnd::WeatherTileResourceProvider::DownloadGeoTileRequest direct;
    direct.dateTime = download.dateTime;
    direct.topLeft = download.topLeft;
    direct.bottomRight = download.bottomRight;
    direct.forceDownload = true;
    direct.localData = false;
    provider.networkAccessAllowed = false;
    provider.downloadGeoTiles(direct, [](bool, uint64_t, uint64_t, const auto &) {});
    QCOMPARE(loopbackClient->connections, 1);
    provider.networkAccessAllowed = true;
    provider.downloadGeoTiles(direct, [](bool, uint64_t, uint64_t, const auto &) {});
    QCOMPARE(loopbackClient->connections, 2);

    QVERIFY(provider.importTileData(QStringLiteral(OSMLIN_WEATHER_FIXTURE)));
    direct.topLeft = {66.0, 33.0};
    direct.bottomRight = direct.topLeft;
    provider.networkAccessAllowed = false;
    bool cached = false;
    provider.downloadGeoTiles(direct, [&](bool success, uint64_t, uint64_t, const auto &) {
        cached = success;
    });
    QVERIFY(cached);
    QCOMPARE(loopbackClient->connections, 2);
}

void WeatherTest::playsOfflineWeatherForecast()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("weather.ini")), QSettings::IniFormat);
    WeatherForecast weather(settings);
    QVERIFY(weather.openForecast(QUrl::fromLocalFile(QStringLiteral(OSMLIN_WEATHER_FIXTURE)), false));
    QTRY_VERIFY(!weather.busy());
    QCOMPARE(weather.times().size(), 2);
    QVERIFY(!weather.playing());

    weather.setSelectedTime(0);
    weather.togglePlayback();
    QVERIFY(weather.playing());
    weather.togglePlayback();
    QVERIFY(!weather.playing());
    QCOMPARE(weather.selectedTime(), 0);

    weather.togglePlayback();
    QTRY_COMPARE_WITH_TIMEOUT(weather.selectedTime(), 1, 2000);
    QVERIFY(weather.playing());
    QTRY_COMPARE_WITH_TIMEOUT(weather.selectedTime(), 0, 2000);
    QVERIFY(weather.playing());
    weather.setSelectedTime(1);
    QVERIFY(!weather.playing());
    weather.togglePlayback();
    QVERIFY(!weather.playing());
    QCOMPARE(weather.selectedTime(), 1);
}

void WeatherTest::playbackStopsBeforeTimeBoundaries()
{
    int selected = 0;
    WeatherPlayback playback({}, {}, [&] { return selected; }, [&](int frame) { selected = frame; });
    const auto start = QDateTime(QDate(2026, 1, 15), QTime(12, 0), QTimeZone::LocalTime);
    const QVector<qint64> times{start.toMSecsSinceEpoch(), start.addSecs(5 * 3600).toMSecsSinceEpoch(),
                                start.addSecs(6 * 3600).toMSecsSinceEpoch()};
    QVERIFY(playback.canPlay(times, 0));
    playback.toggle(times, 0, false);
    QTRY_COMPARE_WITH_TIMEOUT(selected, 1, 2500);
    QTRY_COMPARE_WITH_TIMEOUT(selected, 0, 2500);
    playback.stop();

    const auto evening = QDateTime(QDate(2026, 1, 15), QTime(22, 0), QTimeZone::LocalTime);
    const auto midnight = evening.date().addDays(1).startOfDay(evening.timeZone());
    const QVector<qint64> overnight{evening.toMSecsSinceEpoch(), midnight.addSecs(-60).toMSecsSinceEpoch(),
                                    midnight.toMSecsSinceEpoch()};
    playback.toggle(overnight, 0, false);
    QTRY_COMPARE_WITH_TIMEOUT(selected, 1, 2500);
    QTRY_COMPARE_WITH_TIMEOUT(selected, 0, 2500);
    playback.stop();
    QVERIFY(!playback.canPlay(overnight, 1));
}

void WeatherTest::playbackPausesForPendingTiles()
{
    int selected = 0;
    bool processing = true;
    int checks = 0;
    WeatherPlayback playback({}, [&] { ++checks; return processing; },
                             [&] { return selected; }, [&](int frame) { selected = frame; });
    const auto start = QDateTime(QDate(2026, 1, 15), QTime(12, 0), QTimeZone::LocalTime);
    const QVector<qint64> times{start.toMSecsSinceEpoch(), start.addSecs(3600).toMSecsSinceEpoch()};
    playback.toggle(times, 0, false);
    QTRY_VERIFY_WITH_TIMEOUT(checks > 0, 2500);
    QCOMPARE(selected, 0);
    QVERIFY(playback.playing());
    processing = false;
    QTRY_COMPARE_WITH_TIMEOUT(selected, 1, 2500);
    playback.stop();
}

void WeatherTest::playbackCanStopDuringStartNotification()
{
    int selected = 0;
    WeatherPlayback playback({}, {}, [&] { return selected; }, [&](int frame) { selected = frame; });
    const auto start = QDateTime(QDate(2026, 1, 15), QTime(12, 0), QTimeZone::LocalTime);
    const QVector<qint64> times{start.toMSecsSinceEpoch(), start.addSecs(3600).toMSecsSinceEpoch()};
    QList<bool> states;
    connect(&playback, &WeatherPlayback::playingChanged, &playback, [&] {
        states.append(playback.playing());
        if (playback.playing())
            playback.stop();
    });
    playback.toggle(times, 0, false);
    QCOMPARE(states, (QList<bool>{true, false}));
    QVERIFY(!playback.playing());
    QCOMPARE(selected, 0);
}

void WeatherTest::weatherOpacityIsProfileScoped()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("weather-opacity.ini")), QSettings::IniFormat);
    settings.setValue(QStringLiteral("weather/band"), WeatherForecast::Wind);
    ApplicationProfiles profiles(settings);
    WeatherForecast weather(settings, QString(), {}, nullptr, &profiles);
    QCOMPARE(weather.band(), WeatherForecast::Wind);
    profiles.setActive(QStringLiteral("bicycle"));
    QCOMPARE(weather.band(), WeatherForecast::Off);
    profiles.setActive(QStringLiteral("default"));
    QCOMPARE(weather.band(), WeatherForecast::Wind);
    weather.setBand(WeatherForecast::Off);

    QVERIFY(!weather.ecmwfSelected());
    QSignalSpy modelChanges(&weather, &WeatherForecast::modelChanged);
    weather.setEcmwfSelected(true);
    QVERIFY(weather.ecmwfSelected());
    QCOMPARE(modelChanges.size(), 1);
    weather.setEcmwfSelected(true);
    QCOMPARE(modelChanges.size(), 1);
    profiles.setActive(QStringLiteral("bicycle"));
    QVERIFY(!weather.ecmwfSelected());
    profiles.setActive(QStringLiteral("default"));
    QVERIFY(weather.ecmwfSelected());
    weather.clear();
    QVERIFY(weather.ecmwfSelected());
    WeatherForecast restored(settings, QString(), {}, nullptr, &profiles);
    QVERIFY(restored.ecmwfSelected());
    settings.setValue(QStringLiteral("profiles/default/weather/source"), QStringLiteral("invalid"));
    QVERIFY(!restored.ecmwfSelected());
    weather.setEcmwfSelected(true);

    QCOMPARE(weather.band(), WeatherForecast::Off);
    weather.setBand(WeatherForecast::Clouds);
    QCOMPARE(weather.opacity(), .5f);
    weather.setOpacity(.32f);
    QCOMPARE(weather.opacity(), .32f);
    QVERIFY(!weather.supportsContourBand(WeatherForecast::Wind));
    weather.setContourBand(WeatherForecast::Wind);
    QCOMPARE(weather.contourBand(), WeatherForecast::Off);
    weather.setContourBand(WeatherForecast::Pressure);
    weather.setContourOpacity(.25f);

    profiles.setActive(QStringLiteral("bicycle"));
    QCOMPARE(weather.band(), WeatherForecast::Off);
    QCOMPARE(weather.opacity(), 0.0f);
    QCOMPARE(weather.contourBand(), WeatherForecast::Off);
    QCOMPARE(weather.contourOpacity(), .5f);
    QVERIFY(weather.supportsContourBand(WeatherForecast::Wind));
    weather.setContourBand(WeatherForecast::Wind);
    weather.setBand(WeatherForecast::Clouds);
    weather.setOpacity(.8f);
    weather.setBand(WeatherForecast::Precipitation);
    QCOMPARE(weather.opacity(), .7f);
    weather.setOpacity(.42f);

    profiles.setActive(QStringLiteral("default"));
    QCOMPARE(weather.contourBand(), WeatherForecast::Pressure);
    QCOMPARE(weather.contourOpacity(), .25f);
    QCOMPARE(weather.band(), WeatherForecast::Clouds);
    QCOMPARE(weather.opacity(), .32f);
    weather.setBand(WeatherForecast::Clouds);
    QCOMPARE(weather.opacity(), .32f);

    profiles.setActive(QStringLiteral("bicycle"));
    QCOMPARE(weather.contourBand(), WeatherForecast::Wind);
    QCOMPARE(weather.band(), WeatherForecast::Precipitation);
    QCOMPARE(weather.opacity(), .42f);
    weather.setBand(WeatherForecast::Clouds);
    QCOMPARE(weather.opacity(), .8f);
    weather.setBand(WeatherForecast::Precipitation);
    QCOMPARE(weather.opacity(), .42f);
}

void WeatherTest::weatherOpacityPersistsAcrossReconstruction()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto settingsPath = directory.filePath(QStringLiteral("weather-opacity.ini"));
    QSettings settings(settingsPath, QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    WeatherForecast weather(settings, QString(), {}, nullptr, &profiles);

    weather.setBand(WeatherForecast::Clouds);
    weather.setOpacity(.31f);
    profiles.setActive(QStringLiteral("bicycle"));
    weather.setBand(WeatherForecast::Clouds);
    weather.setOpacity(.83f);
    settings.sync();
    QCOMPARE(settings.status(), QSettings::NoError);

    const auto reopenedPath = directory.filePath(QStringLiteral("weather-opacity-reopened.ini"));
    QVERIFY(QFile::copy(settingsPath, reopenedPath));
    QSettings reopenedSettings(reopenedPath, QSettings::IniFormat);
    ApplicationProfiles reopenedProfiles(reopenedSettings);
    WeatherForecast reopened(reopenedSettings, QString(), {}, nullptr, &reopenedProfiles);

    QCOMPARE(reopenedProfiles.active(), QStringLiteral("default"));
    QCOMPARE(reopened.band(), WeatherForecast::Clouds);
    QCOMPARE(reopened.opacity(), .31f);
    reopenedProfiles.setActive(QStringLiteral("bicycle"));
    QCOMPARE(reopened.band(), WeatherForecast::Clouds);
    QCOMPARE(reopened.opacity(), .83f);
}
