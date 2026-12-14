#include <OsmAndCore/QtExtensions.h>

#include "WeatherTest.h"
#include "mapview/TestSupport.h"
#include "map/MapView.h"
#include "weather/WeatherForecast.h"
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
#include <QTcpServer>
#include <QTcpSocket>
#include <QThread>
#include <QtTest>

#include <OsmAndCore/IQueryController.h>
#include <OsmAndCore/Map/GeoTileObjectsProvider.h>
#include <OsmAndCore/SimpleQueryController.h>
#include <OsmAndCore/Map/GeoBandSettings.h>
#include <OsmAndCore/Map/WeatherTileResourceProvider.h>
#include <OsmAndCore/Map/WeatherTileResourcesManager.h>
#include <OsmAndCore/Utilities.h>
#include <OsmAndCore/WebClient.h>
#include <atomic>
#include <future>

using namespace MapViewTestSupport;

namespace {
QByteArray forecastTileArchive()
{
    const auto connection = QStringLiteral("weather-download-fixture");
    const auto remove = qScopeGuard([&] { QSqlDatabase::removeDatabase(connection); });
    auto db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connection);
    db.setDatabaseName(QStringLiteral(OSMLIN_WEATHER_FIXTURE));
    db.setConnectOptions(QStringLiteral("QSQLITE_OPEN_READONLY"));
    if (!db.open())
        return {};
    QSqlQuery query(db);
    if (!query.exec(QStringLiteral("SELECT image FROM tiles ORDER BY forecastdate LIMIT 1")) || !query.next())
        return {};
    const auto tiff = query.value(0).toByteArray();
    return tiff.isEmpty() ? QByteArray{} : MapDownloadFixtures::archiveBytes("forecast.tiff", tiff, false);
}

class FixtureForecastClient final : public OsmAnd::WebClient
{
public:
    explicit FixtureForecastClient(QByteArray payload) : m_payload(std::move(payload)) {}

    long long downloadFile(const QString &url, const QString &filename, long long,
                           OsmAnd::IWebClient::DataRequest &request) const override
    {
        urls.append(QUrl(url));
        if (waitForCancel) {
            waiting.store(true);
            for (int attempt = 0; attempt < 400 && !request.queryController->isAborted(); ++attempt)
                QThread::msleep(5);
            return -1;
        }
        if (urls.size() <= skip || urls.size() > frames || !MapDownloadFixtures::writeFile(filename, m_payload))
            return -1;
        return QDateTime::currentMSecsSinceEpoch();
    }

    mutable QList<QUrl> urls;
    int frames = 2;
    int skip = 0;
    bool waitForCancel = false;
    mutable std::atomic_bool waiting{false};

private:
    const QByteArray m_payload;
};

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
class CountingImportClient final : public OsmAnd::IWebClient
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

QColor changedMapPixel(QQuickWindow *window, const QColor &plain = {}, const QColor &previous = {})
{
    const auto image = mapImage(window);
    const auto pixel = image.isNull() ? QColor() : image.pixelColor(image.width() / 2, image.height() / 2);
    return pixel == plain || pixel == previous ? QColor() : pixel;
}
}

void WeatherTest::importedWeatherContourNetworkBoundary()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("weather.ini")), QSettings::IniFormat);
    const auto client = std::make_shared<CountingImportClient>();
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
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("weather.ini")), QSettings::IniFormat);
    const auto cache = directory.filePath(QStringLiteral("forecast"));
    const auto archive = forecastTileArchive();
    QVERIFY(!archive.isEmpty());
    const auto client = std::make_shared<FixtureForecastClient>(archive);
    const QPointF riga(24.159547, 56.92607);
    QString path;
    QDateTime selected;
    {
        WeatherForecast forecast(settings, cache, client);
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
        QCOMPARE(client->urls.size(), 73);
        for (const auto &url : client->urls) {
            QCOMPARE(url.scheme(), QStringLiteral("https"));
            QCOMPARE(url.host(), QStringLiteral("osmand.net"));
            QVERIFY(url.path().startsWith(QStringLiteral("/weather/gfs/tiff/")));
            QVERIFY(url.path().endsWith(QStringLiteral("/4_9_11.tiff.gz")));
        }
        QCOMPARE(client->urls.at(0).path().section(u'/', 4, 4),
                 OsmAnd::Utilities::getDateTimeString(forecast.times().constFirst().toDateTime().toMSecsSinceEpoch()));
        path = settings.value(QStringLiteral("weather/file")).toString();
        QVERIFY(QFileInfo::exists(path));
        forecast.setSelectedTime(0);
        selected = forecast.times().at(forecast.selectedTime()).toDateTime();

        client->urls.clear();
        client->frames = 0;
        QVERIFY(forecast.downloadAt(riga, true));
        QTRY_VERIFY(!forecast.busy());
        QVERIFY(!forecast.error().isEmpty());
        QVERIFY(client->urls.size() >= 55 && client->urls.size() <= 57);
        QVERIFY(client->urls.constFirst().path().startsWith(QStringLiteral("/weather/ecmwf/tiff/")));
        const QSet<QUrl> unique(client->urls.cbegin(), client->urls.cend());
        QCOMPARE(unique.size(), client->urls.size());
        QCOMPARE(settings.value(QStringLiteral("weather/file")).toString(), path);
        QCOMPARE(forecast.times().at(forecast.selectedTime()).toDateTime(), selected);

        client->waitForCancel = true;
        QVERIFY(forecast.downloadAt(riga, true));
        QTRY_VERIFY(client->waiting.load());
        forecast.cancelDownload();
        QTRY_VERIFY(!forecast.busy());
        QVERIFY(forecast.error().isEmpty());
        QCOMPARE(QDir(cache).entryList(QDir::Files), QStringList{QFileInfo(path).fileName()});
    }
    WeatherForecast restored(settings, cache, client);
    QTRY_VERIFY(!restored.busy());
    QCOMPARE(restored.title(), QStringLiteral("GFS forecast"));
    QCOMPARE(restored.times().at(restored.selectedTime()).toDateTime(), selected);
    QVERIFY(!restored.downloadSummary().isEmpty());
    restored.clear();
    QVERIFY(restored.title().isEmpty());
    QVERIFY(!QFileInfo::exists(path));
}

void WeatherTest::refreshesRegionalWeatherForecast()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("weather.ini")), QSettings::IniFormat);
    const auto cache = directory.filePath(QStringLiteral("forecast"));
    const auto archive = forecastTileArchive();
    QVERIFY(!archive.isEmpty());
    const auto client = std::make_shared<FixtureForecastClient>(archive);
    const auto region = QStringLiteral("latvia");
    const QVariantList bounds{QRectF(QPointF(24, 56.8), QPointF(24.4, 57.1))};
    QString path;
    {
        WeatherForecast forecast(settings, cache, client);
        QCOMPARE(forecast.updateInterval(), WeatherForecast::Manual);
        QVERIFY(forecast.downloadRegion(region, bounds, false));
        QTRY_VERIFY(!forecast.busy());
        QCOMPARE(forecast.downloadedRegion(), region);
        forecast.setUpdateInterval(WeatherForecast::Daily);
        QCOMPARE(client->urls.size(), 73);
        path = settings.value(QStringLiteral("weather/file")).toString();
        QVERIFY(QFileInfo::exists(path));
    }

    client->urls.clear();
    auto installed = settings.value(QStringLiteral("weatherRegions/installed")).toMap();
    auto entry = installed.value(region).toMap();
    entry.insert(QStringLiteral("lastRefresh"), QDateTime::currentDateTimeUtc().addDays(-2).toMSecsSinceEpoch());
    installed.insert(region, entry);
    settings.setValue(QStringLiteral("weatherRegions/installed"), installed);
    {
        WeatherForecast restored(settings, cache, client);
        // The restored forecast briefly becomes idle before the queued refresh starts.
        QTRY_VERIFY_WITH_TIMEOUT(settings.value(QStringLiteral("weather/file")).toString() != path, 30000);
        QTRY_VERIFY(!restored.busy());
        QCOMPARE(restored.updateInterval(), WeatherForecast::Daily);
        QCOMPARE(restored.downloadedRegion(), region);
        QCOMPARE(client->urls.size(), 73);
        QVERIFY(restored.error().isEmpty());
        const auto refreshed = settings.value(QStringLiteral("weather/file")).toString();
        QVERIFY(refreshed != path && QFileInfo::exists(refreshed));
        QVERIFY(!QFileInfo::exists(path));
        restored.setWifiOnly(true);
        restored.clear();
        QVERIFY(restored.downloadedRegion().isEmpty());
        QVERIFY(!restored.wifiOnly());
    }
}

void WeatherTest::preservesWeatherOnIncompleteRefresh()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("weather.ini")), QSettings::IniFormat);
    const auto archive = forecastTileArchive();
    QVERIFY(!archive.isEmpty());
    const auto client = std::make_shared<FixtureForecastClient>(archive);
    client->frames = 2;
    const auto cache = directory.filePath(QStringLiteral("forecast"));
    const auto now = QDate(2026, 1, 15).startOfDay().addSecs(30 * 60);
    const auto clock = [now] { return now.toMSecsSinceEpoch(); };
    WeatherForecast forecast(settings, cache, client, nullptr, nullptr, {}, clock);
    const QVariantList bounds{QRectF(24, 56.8, .4, .3)};
    QVERIFY(forecast.downloadRegion(QStringLiteral("latvia"), bounds, false));
    QTRY_VERIFY(!forecast.busy());
    QVERIFY2(forecast.error().isEmpty(), qPrintable(forecast.error()));
    const auto path = settings.value(QStringLiteral("weather/file")).toString();
    const auto previousTimes = forecast.times();
    QCOMPARE(previousTimes.size(), 2);
    QVERIFY(previousTimes.constFirst().toDateTime() < now);
    QVERIFY(previousTimes.constLast().toDateTime() > now);

    client->urls.clear();
    client->skip = 2;
    client->frames = 5;
    QVERIFY(forecast.downloadRegion(QStringLiteral("latvia"), bounds, false));
    QTRY_VERIFY(!forecast.busy());
    QVERIFY2(forecast.error().isEmpty(), qPrintable(forecast.error()));
    const auto refreshed = settings.value(QStringLiteral("weather/file")).toString();
    QVERIFY(refreshed != path);
    QVERIFY(!forecast.times().contains(previousTimes.constFirst()));
    QCOMPARE(forecast.times().constFirst(), previousTimes.constLast());
    QCOMPARE(forecast.times().size(), 4);
    QVERIFY(forecast.times().constLast().toDateTime() > previousTimes.constLast().toDateTime());
    QVERIFY(QFileInfo::exists(refreshed));
    QVERIFY(!QFileInfo::exists(path));
    QCOMPARE(QDir(cache).entryList(QDir::Files).size(), 1);
    WeatherForecast restored(settings, cache, client, nullptr, nullptr, {}, clock);
    QTRY_VERIFY(!restored.busy());
    QCOMPARE(restored.times(), forecast.times());
}

void WeatherTest::weatherFramesRequireCompleteCoverage()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("weather.ini")), QSettings::IniFormat);
    const auto archive = forecastTileArchive();
    QVERIFY(!archive.isEmpty());
    const auto client = std::make_shared<FixtureForecastClient>(archive);
    // Two distant tiles: first frame succeeds for both; the next for one only.
    client->frames = 3;
    WeatherForecast forecast(settings, directory.filePath(QStringLiteral("forecast")), client);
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
        {QStringLiteral("unrelated"), {}, {}, {}, {polygon(-110, 40, -109, 41)}}
    });
    const auto region = maps.weatherRegionAt(QPointF(24, 54));
    QCOMPARE(region.value(QStringLiteral("id")).toString(), QStringLiteral("parent"));
    const auto bounds = region.value(QStringLiteral("bounds")).toList();
    QCOMPARE(bounds.size(), 3);
    QVERIFY(bounds.at(0).toRectF().contains(QPointF(24, 54)));
    QVERIFY(bounds.at(1).toRectF().contains(QPointF(30.5, 60.5)));
    QVERIFY(bounds.at(2).toRectF().contains(QPointF(-99.5, 40.5)));
}

void WeatherTest::weatherRealRegionManifest()
{
    const auto regionsFile = qEnvironmentVariable("OSMLIN_REGIONS_FILE");
    if (!QFileInfo::exists(regionsFile))
        QSKIP("Set OSMLIN_REGIONS_FILE to a real OsmAnd regions.ocbf fixture");
    const QTemporaryDir directory;
    MapDownloads maps(directory.path());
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
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    const auto client = std::make_shared<FixtureForecastClient>(forecastTileArchive());
    client->frames = expectedTiles.size() * 2;
    WeatherForecast forecast(settings, directory.filePath(QStringLiteral("forecast")), client);
    QVERIFY(forecast.downloadRegion(id, bounds, false, region.value(QStringLiteral("title")).toString()));
    QTRY_VERIFY_WITH_TIMEOUT(!forecast.busy(), 30000);
    QVERIFY2(forecast.error().isEmpty(), qPrintable(forecast.error()));
    QCOMPARE(forecast.times().size(), 2);
    const QSet<QUrl> unique(client->urls.cbegin(), client->urls.cend());
    QCOMPARE(unique.size(), client->urls.size());
    QCOMPARE(client->urls.size(), 73 * expectedTiles.size());
    QSet<QString> actualTiles;
    for (const auto &url : client->urls)
        actualTiles.insert(url.fileName());
    QCOMPARE(actualTiles, expectedTiles);
    const auto manifest = settings.value(QStringLiteral("weatherRegions/installed")).toMap().value(id).toMap();
    QCOMPARE(manifest.value(QStringLiteral("bounds")).toList(), bounds);
    QVERIFY(QFileInfo::exists(manifest.value(QStringLiteral("path")).toString()));
}

void WeatherTest::weatherRefreshRecoveryAcrossRestart()
{
    const QTemporaryDir directory;
    const auto ini = directory.filePath(QStringLiteral("weather.ini"));
    const auto cache = directory.filePath(QStringLiteral("forecast"));
    const auto region = QStringLiteral("latvia");
    const QVariantList bounds{QRectF(24, 56.8, .4, .3)};
    const QVariantList changedBounds{QRectF(24, 56.8, .4, .3), QRectF(-100, 40, .1, .1)};
    const auto client = std::make_shared<FixtureForecastClient>(forecastTileArchive());
    QString path;
    QVariantList times;
    {
        QSettings settings(ini, QSettings::IniFormat);
        WeatherForecast forecast(settings, cache, client, nullptr, nullptr, [] { return true; });
        QVERIFY(forecast.downloadRegion(region, bounds, false));
        QTRY_VERIFY(!forecast.busy());
        QVERIFY2(forecast.error().isEmpty(), qPrintable(forecast.error()));
        path = settings.value(QStringLiteral("weather/file")).toString();
        times = forecast.times();
        forecast.setWifiOnly(true);
        forecast.setUpdateInterval(WeatherForecast::Daily);
        settings.sync();
        // A partial forecast using a different model must never replace or mix.
        client->urls.clear();
        client->frames = 2;
        QVERIFY(forecast.downloadRegion(region, bounds, true));
        QTRY_VERIFY(!forecast.busy());
        QVERIFY(!forecast.error().isEmpty());
        QCOMPARE(settings.value(QStringLiteral("weather/file")).toString(), path);
        QCOMPARE(forecast.times(), times);
        // Nor may an incomplete new geographic coverage replace the old one.
        client->urls.clear();
        client->frames = 2;
        QVERIFY(forecast.downloadRegion(region, changedBounds, false));
        QTRY_VERIFY(!forecast.busy());
        QVERIFY(!forecast.error().isEmpty());
        QCOMPARE(settings.value(QStringLiteral("weather/file")).toString(), path);
        QCOMPARE(forecast.times(), times);
        client->urls.clear();
        client->frames = 0;
        QVERIFY(forecast.downloadRegion(region, bounds, false));
        QTRY_VERIFY(!forecast.busy());
        QVERIFY(!forecast.error().isEmpty());
        QCOMPARE(settings.value(QStringLiteral("weather/file")).toString(), path);
        client->waitForCancel = true;
        client->waiting.store(false);
        QVERIFY(forecast.downloadRegion(region, bounds, false));
        QTRY_VERIFY(client->waiting.load());
        forecast.cancelDownload();
        QTRY_VERIFY(!forecast.busy());
        QCOMPARE(settings.value(QStringLiteral("weather/file")).toString(), path);
        QVERIFY(QFileInfo::exists(path));
    }
    client->urls.clear();
    {
        QSettings settings(ini, QSettings::IniFormat);
        WeatherForecast restored(settings, cache, client, nullptr, nullptr, [] { return false; });
        QTRY_VERIFY(!restored.busy());
        QCOMPARE(restored.downloadedRegion(), region);
        QCOMPARE(restored.times(), times);
        QCOMPARE(restored.updateInterval(), WeatherForecast::Daily);
        QVERIFY(restored.wifiOnly());
        QCOMPARE(settings.value(QStringLiteral("weather/file")).toString(), path);
        QVERIFY(client->urls.isEmpty());
        QCOMPARE(QDir(cache).entryList(QDir::Files), QStringList{QFileInfo(path).fileName()});
    }
}

void WeatherTest::retainsDownloadedWeatherRegions()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("weather.ini")), QSettings::IniFormat);
    const auto cache = directory.filePath(QStringLiteral("forecast"));
    const auto archive = forecastTileArchive();
    QVERIFY(!archive.isEmpty());
    const auto client = std::make_shared<FixtureForecastClient>(archive);
    const auto latvia = QStringLiteral("latvia");
    const auto estonia = QStringLiteral("estonia");
    const QVariantList latviaBounds{QRectF(QPointF(24, 56.8), QPointF(24.4, 57.1))};
    const QVariantList estoniaBounds{QRectF(QPointF(24.6, 59.3), QPointF(24.9, 59.5))};
    QString latviaPath;
    QString estoniaPath;
    {
        WeatherForecast forecast(settings, cache, client);
        QVERIFY(forecast.downloadRegion(latvia, latviaBounds, false, QStringLiteral("Latvia")));
        QTRY_VERIFY(!forecast.busy());
        QCOMPARE(forecast.downloadedRegion(), latvia);
        latviaPath = settings.value(QStringLiteral("weather/file")).toString();

        client->urls.clear();
        QVERIFY(forecast.downloadRegion(estonia, estoniaBounds, false, QStringLiteral("Estonia")));
        QTRY_VERIFY(!forecast.busy());
        QCOMPARE(forecast.downloadedRegion(), estonia);
        estoniaPath = settings.value(QStringLiteral("weather/file")).toString();
        QVERIFY(latviaPath != estoniaPath);
        QVERIFY(QFileInfo::exists(latviaPath));
        QVERIFY(QFileInfo::exists(estoniaPath));
        QCOMPARE(forecast.installedRegions().size(), 2);
        // A refresh with data only for the first of two distant tiles must not
        // replace the previous complete region with a geographically partial one.
        client->urls.clear();
        client->frames = 1;
        QVERIFY(forecast.downloadRegion(estonia, {QRectF(24.6, 59.3, .3, .2),
                                                   QRectF(-100, 40, .1, .1)}, false));
        QTRY_VERIFY(!forecast.busy());
        QVERIFY(!forecast.error().isEmpty());
        QCOMPARE(settings.value(QStringLiteral("weather/file")).toString(), estoniaPath);
        QVERIFY(QFileInfo::exists(estoniaPath));
        client->frames = 2;
        for (const auto &item : forecast.installedRegions()) {
            const auto metadata = item.toMap();
            const auto path = metadata.value(QStringLiteral("id")).toString() == latvia ? latviaPath : estoniaPath;
            QCOMPARE(metadata.value(QStringLiteral("size")).toLongLong(), QFileInfo(path).size());
            QVERIFY(metadata.value(QStringLiteral("lastRefresh")).toDateTime().isValid());
        }

        client->urls.clear();
        client->waitForCancel = true;
        QVERIFY(forecast.downloadRegion(latvia, latviaBounds, false));
        QTRY_VERIFY(client->waiting.load());
        forecast.cancelDownload();
        QTRY_VERIFY(!forecast.busy());
        QCOMPARE(forecast.downloadedRegion(), estonia);
        QCOMPARE(forecast.installedRegions().size(), 2);
        QVERIFY(forecast.openRegion(latvia));
        QTRY_VERIFY(!forecast.busy());
        forecast.setUpdateInterval(WeatherForecast::Daily);
        forecast.setWifiOnly(true);
        QVERIFY(forecast.openRegion(estonia));
        QTRY_VERIFY(!forecast.busy());
        QCOMPARE(forecast.updateInterval(), WeatherForecast::Manual);
        QVERIFY(!forecast.wifiOnly());
    }

    client->urls.clear();
    WeatherForecast restored(settings, cache, client);
    QTRY_VERIFY(!restored.busy());
    QCOMPARE(restored.downloadedRegion(), estonia);
    QCOMPARE(restored.installedRegions().size(), 2);
    for (const auto &item : restored.installedRegions()) {
        const auto metadata = item.toMap();
        QVERIFY(metadata.value(QStringLiteral("lastRefresh")).toDateTime().isValid());
        QVERIFY(metadata.value(QStringLiteral("size")).toLongLong() > 0);
    }
    QVERIFY(restored.openRegion(latvia));
    QTRY_VERIFY(!restored.busy());
    QCOMPARE(restored.downloadedRegion(), latvia);
    QCOMPARE(restored.updateInterval(), WeatherForecast::Daily);
    QVERIFY(restored.wifiOnly());
    QVERIFY(client->urls.isEmpty());
    restored.clear();
    QCOMPARE(restored.installedRegions().size(), 1);
    QVERIFY(!QFileInfo::exists(latviaPath));
    QVERIFY(QFileInfo::exists(estoniaPath));
    QVERIFY(restored.openRegion(estonia));
    QTRY_VERIFY(!restored.busy());
    QCOMPARE(restored.downloadedRegion(), estonia);
    QVERIFY(client->urls.isEmpty());
}

void WeatherTest::refreshesInactiveWeatherRegion()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("weather.ini")), QSettings::IniFormat);
    const auto cache = directory.filePath(QStringLiteral("forecast"));
    const auto archive = forecastTileArchive();
    QVERIFY(!archive.isEmpty());
    const auto client = std::make_shared<FixtureForecastClient>(archive);
    const auto latvia = QStringLiteral("latvia");
    const auto estonia = QStringLiteral("estonia");
    const auto installedKey = QStringLiteral("weatherRegions/installed");
    const auto fileKey = QStringLiteral("weather/file");
    QString latviaPath;
    QString estoniaPath;
    {
        WeatherForecast forecast(settings, cache, client);
        QVERIFY(forecast.downloadRegion(latvia, {QRectF(24, 56.8, .4, .3)}, false));
        QTRY_VERIFY(!forecast.busy());
        latviaPath = settings.value(fileKey).toString();
        forecast.setUpdateInterval(WeatherForecast::Daily);
        client->urls.clear();
        QVERIFY(forecast.downloadRegion(estonia, {QRectF(24.6, 59.3, .3, .2)}, false));
        QTRY_VERIFY(!forecast.busy());
        estoniaPath = settings.value(fileKey).toString();
    }

    auto installed = settings.value(installedKey).toMap();
    auto entry = installed.value(latvia).toMap();
    entry.insert(QStringLiteral("lastRefresh"), QDateTime::currentDateTimeUtc().addDays(-2).toMSecsSinceEpoch());
    installed.insert(latvia, entry);
    settings.setValue(installedKey, installed);
    client->urls.clear();

    WeatherForecast restored(settings, cache, client);
    QTRY_VERIFY(!restored.busy());
    QCOMPARE(restored.downloadedRegion(), estonia);
    QCOMPARE(restored.updateInterval(), WeatherForecast::Manual);
    QCOMPARE(settings.value(fileKey).toString(), estoniaPath);
    QCOMPARE(client->urls.size(), 73);
    const auto refreshed = settings.value(installedKey).toMap().value(latvia).toMap();
    const auto refreshedPath = refreshed.value(QStringLiteral("path")).toString();
    QVERIFY(refreshedPath != latviaPath && QFileInfo::exists(refreshedPath));
    QVERIFY(!QFileInfo::exists(latviaPath));
    QVERIFY(QFileInfo::exists(estoniaPath));
    for (const auto &item : restored.installedRegions()) {
        const auto metadata = item.toMap();
        if (metadata.value(QStringLiteral("id")).toString() == latvia) {
            QCOMPARE(metadata.value(QStringLiteral("lastRefresh")).toDateTime().toMSecsSinceEpoch(),
                     refreshed.value(QStringLiteral("lastRefresh")).toLongLong());
            QCOMPARE(metadata.value(QStringLiteral("size")).toLongLong(), QFileInfo(refreshedPath).size());
        }
    }
    QVERIFY(restored.openRegion(latvia));
    QTRY_VERIFY(!restored.busy());
    QCOMPARE(restored.updateInterval(), WeatherForecast::Daily);
    QCOMPARE(client->urls.size(), 73);
}

void WeatherTest::refreshesQueuedWeatherRegionsWithoutOpenForecast()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("weather.ini")), QSettings::IniFormat);
    const auto cache = directory.filePath(QStringLiteral("forecast"));
    const auto archive = forecastTileArchive();
    QVERIFY(!archive.isEmpty());
    const auto client = std::make_shared<FixtureForecastClient>(archive);
    const auto key = QStringLiteral("weatherRegions/installed");
    const QStringList regions{QStringLiteral("estonia"), QStringLiteral("latvia")};
    {
        WeatherForecast forecast(settings, cache, client);
        for (const auto &region : regions) {
            client->urls.clear();
            QVERIFY(forecast.downloadRegion(region, {QRectF(24, 56.8, .4, .3)}, false));
            QTRY_VERIFY(!forecast.busy());
            forecast.setUpdateInterval(WeatherForecast::Daily);
        }
    }

    auto installed = settings.value(key).toMap();
    for (const auto &region : regions) {
        auto entry = installed.value(region).toMap();
        entry.insert(QStringLiteral("lastRefresh"), QDateTime::currentDateTimeUtc().addDays(-2).toMSecsSinceEpoch());
        installed.insert(region, entry);
    }
    settings.setValue(key, installed);
    // A selected file that disappeared must not prevent the independent
    // scheduled region queue from running at startup.
    settings.setValue(QStringLiteral("weather/currentRegion"), QStringLiteral("missing"));
    settings.setValue(QStringLiteral("weather/file"), directory.filePath(QStringLiteral("missing.tifsqlite")));
    client->urls.clear();
    client->frames = 0;
    {
        WeatherForecast forecast(settings, cache, client);
        QTRY_COMPARE_WITH_TIMEOUT(client->urls.size(), 146, 30000);
        QTRY_VERIFY(!forecast.busy());
        QCOMPARE(settings.value(key).toMap(), installed);
        for (const auto &region : regions)
            QVERIFY(QFileInfo::exists(installed.value(region).toMap().value(QStringLiteral("path")).toString()));
    }

    client->urls.clear();
    client->frames = 200;
    {
        WeatherForecast forecast(settings, cache, client);
        QTRY_COMPARE_WITH_TIMEOUT(client->urls.size(), 146, 30000);
        QTRY_VERIFY(!forecast.busy());
        const auto refreshed = settings.value(key).toMap();
        for (const auto &region : regions) {
            const auto oldEntry = installed.value(region).toMap();
            const auto newEntry = refreshed.value(region).toMap();
            QVERIFY(newEntry.value(QStringLiteral("path")) != oldEntry.value(QStringLiteral("path")));
            QCOMPARE(newEntry.value(QStringLiteral("interval")).toInt(), int(WeatherForecast::Daily));
            QVERIFY(QFileInfo::exists(newEntry.value(QStringLiteral("path")).toString()));
            QVERIFY(!QFileInfo::exists(oldEntry.value(QStringLiteral("path")).toString()));
        }
    }
}

void WeatherTest::weatherWifiOnlyDefersUpdates()
{
    const QTemporaryDir directory;
    QSettings settings(directory.filePath(QStringLiteral("weather.ini")), QSettings::IniFormat);
    const auto client = std::make_shared<FixtureForecastClient>(forecastTileArchive());
    bool wifi = true;
    const auto cache = directory.filePath(QStringLiteral("forecast"));
    const auto key = QStringLiteral("weatherRegions/installed");
    const auto region = QStringLiteral("latvia");
    const QVariantList bounds{QRectF(24, 56.8, .4, .3)};
    QString path;
    {
        WeatherForecast forecast(settings, cache, client, nullptr, nullptr, [&] { return wifi; });
        QVERIFY(forecast.downloadRegion(region, bounds, false));
        QTRY_VERIFY(!forecast.busy());
        path = settings.value(QStringLiteral("weather/file")).toString();
        forecast.setWifiOnly(true);
        forecast.setUpdateInterval(WeatherForecast::Daily);
    }
    auto installed = settings.value(key).toMap();
    auto entry = installed.value(region).toMap();
    entry.insert(QStringLiteral("lastRefresh"), QDateTime::currentDateTimeUtc().addDays(-2).toMSecsSinceEpoch());
    installed.insert(region, entry);
    settings.setValue(key, installed);
    wifi = false;
    client->urls.clear();
    {
        WeatherForecast forecast(settings, cache, client, nullptr, nullptr, [&] { return wifi; });
        QTRY_VERIFY(!forecast.busy());
        QTest::qWait(100);
        QVERIFY(client->urls.isEmpty());
        QVERIFY(!forecast.downloadRegion(region, bounds, false));
        QVERIFY(!forecast.error().isEmpty());
        QCOMPARE(settings.value(QStringLiteral("weather/file")).toString(), path);
        QVERIFY(QFileInfo::exists(path));
        wifi = true;
        // Changing the interval requests a scheduling pass immediately.
        forecast.setUpdateInterval(WeatherForecast::TwiceDaily);
        QTRY_VERIFY_WITH_TIMEOUT(!client->urls.isEmpty(), 10000);
        QTRY_VERIFY_WITH_TIMEOUT(!forecast.busy(), 30000);
        QVERIFY2(forecast.error().isEmpty(), qPrintable(forecast.error()));
        QVERIFY(settings.value(QStringLiteral("weather/file")).toString() != path);
    }
}

void WeatherTest::downloadsWeatherWithTouch()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("weather.ini")), QSettings::IniFormat);
    const auto archive = forecastTileArchive();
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
    QTRY_VERIFY((plain = changedMapPixel(window)).isValid());
    auto *action = window->findChild<QObject *>(QStringLiteral("weatherAction"));
    auto *dialog = window->findChild<QObject *>(QStringLiteral("weatherForecastDialog"));
    QVERIFY(action && dialog && QMetaObject::invokeMethod(action, "trigger"));
    QTRY_VERIFY(dialog->property("opened").toBool());
    waitForLayers(window);
    auto *touch = QTest::createTouchDevice();
    const auto tap = [&](const char *name) {
        auto *item = sceneItem(window->contentItem(), QString::fromLatin1(name));
        QVERIFY2(item && item->isVisible() && item->isEnabled(), name);
        const auto position = sceneCenter(item);
        QTest::touchEvent(window, touch).press(0, position, window);
        QTest::touchEvent(window, touch).release(0, position, window);
    };
    auto *sourceSheet = window->findChild<QObject *>(QStringLiteral("weatherSourceSheet"));
    QVERIFY(sourceSheet);
    tap("openWeatherSource");
    QTRY_VERIFY(sourceSheet->property("opened").toBool());
    waitForLayers(window);
    tap("selectWeatherSource-ECMWF");
    QTRY_VERIFY(!sourceSheet->property("visible").toBool());
    QVERIFY(forecast.ecmwfSelected());
    waitForLayers(window);
    tap("openWeatherSource");
    QTRY_VERIFY(sourceSheet->property("opened").toBool());
    waitForLayers(window);
    tap("cancelWeatherSource");
    QTRY_VERIFY(!sourceSheet->property("visible").toBool());
    QVERIFY(forecast.ecmwfSelected());
    waitForLayers(window);
    tap("openWeatherSource");
    QTRY_VERIFY(sourceSheet->property("opened").toBool());
    waitForLayers(window);
    tap("selectWeatherSource-GFS");
    QTRY_VERIFY(!sourceSheet->property("visible").toBool());
    QVERIFY(!forecast.ecmwfSelected());
    waitForLayers(window);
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
    tap("downloadRegionalWeatherForecast");
    QTRY_COMPARE(forecast.times().size(), 2);
    QVERIFY2(forecast.error().isEmpty(), qPrintable(forecast.error()));
    QTRY_VERIFY(!error->property("visible").toBool());
    QCOMPARE(client->urls.size(), 146);
    const QSet<QUrl> unique(client->urls.cbegin(), client->urls.cend());
    QCOMPARE(unique.size(), client->urls.size());
    QSet<QString> tiles;
    for (const auto &url : client->urls)
        tiles.insert(url.fileName());
    QCOMPARE(tiles, (QSet<QString>{QStringLiteral("4_9_11.tiff.gz"), QStringLiteral("4_10_11.tiff.gz")}));
    QCOMPARE(forecast.downloadedRegion(), QStringLiteral("country"));
    QTRY_VERIFY(!forecast.busy());
    auto *interval = sceneItem(window->contentItem(), QStringLiteral("weatherUpdateInterval"));
    QTRY_VERIFY(interval && interval->isVisible() && interval->isEnabled());
    window->grabWindow();
    const auto intervalPosition = sceneCenter(interval);
    QTest::touchEvent(window, touch).press(0, intervalPosition, window);
    QTest::touchEvent(window, touch).release(0, intervalPosition, window);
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
    const auto wifiPosition = sceneCenter(wifiOnly);
    QTest::touchEvent(window, touch).press(0, wifiPosition, window);
    QTest::touchEvent(window, touch).release(0, wifiPosition, window);
    QTRY_VERIFY(forecast.wifiOnly());
    auto *summary = sceneItem(window->contentItem(), QStringLiteral("weatherDownloadSummary"));
    QVERIFY(summary && summary->isVisible());
    saveScreenshot(window, QStringLiteral("phone-downloaded-weather.png"));
    QVERIFY(QMetaObject::invokeMethod(dialog, "close"));
    QTRY_VERIFY(!dialog->property("visible").toBool());
    waitForLayers(window);
    QTRY_VERIFY_WITH_TIMEOUT(changedMapPixel(window, plain).isValid(), 12000);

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

void WeatherTest::managesOpenCatalogWeatherLifecycle()
{
    using namespace MapDownloadFixtures;
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto name = QStringLiteral("Test_country.tifsqlite");
    const auto path = directory.filePath(name);
    QFile fixture(QStringLiteral(OSMLIN_WEATHER_FIXTURE));
    QVERIFY(fixture.open(QIODevice::ReadOnly));
    const auto bytes = fixture.readAll();
    QVERIFY(writeFile(path, bytes));
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    MapDownloads downloads(directory.path());
    WeatherForecast weather(settings);
    downloads.setLocalOperationGuard([&weather](const QUrl &file) { return weather.localRemovalError(file); });
    connect(&downloads, &MapDownloads::mapRemoved, &weather, &WeatherForecast::localFileRemoved);
    QVERIFY(weather.openForecast(QUrl::fromLocalFile(path), false));
    downloads.changeLocalMap(name, false, MapDownloads::Backup);
    QVERIFY(!downloads.error().isEmpty());
    QVERIFY(QFileInfo::exists(path));
    QTRY_VERIFY(!weather.busy());
    QVERIFY2(weather.error().isEmpty(), qPrintable(weather.error()));
    QCOMPARE(weather.times().size(), 2);
    QVERIFY(QDir().mkpath(directory.filePath(QStringLiteral("backup"))));
    QVERIFY(writeFile(directory.filePath(QStringLiteral("backup/") + name), QByteArray("existing")));
    downloads.changeLocalMap(name, false, MapDownloads::Backup);
    QVERIFY(!downloads.error().isEmpty());
    QCOMPARE(weather.times().size(), 2);
    QCOMPARE(settings.value(QStringLiteral("weather/file")).toString(), QFileInfo(path).canonicalFilePath());
    QVERIFY(QFile::remove(directory.filePath(QStringLiteral("backup/") + name)));
    downloads.changeLocalMap(name, false, MapDownloads::Backup);
    QVERIFY2(downloads.error().isEmpty(), qPrintable(downloads.error()));
    QVERIFY(weather.times().isEmpty());
    QVERIFY(!settings.contains(QStringLiteral("weather/file")));
    downloads.changeLocalMap(name, true, MapDownloads::Restore);
    QVERIFY2(downloads.error().isEmpty(), qPrintable(downloads.error()));
    QVERIFY(weather.openForecast(QUrl::fromLocalFile(path), false));
    QTRY_VERIFY(!weather.busy());
    QCOMPARE(weather.times().size(), 2);
    downloads.changeLocalMap(name, false, MapDownloads::Delete);
    QVERIFY2(downloads.error().isEmpty(), qPrintable(downloads.error()));
    QVERIFY(weather.times().isEmpty());
    WeatherForecast restored(settings);
    QTRY_VERIFY(!restored.busy());
    QVERIFY(restored.times().isEmpty());
    QVERIFY(restored.error().isEmpty());
}

void WeatherTest::opensCatalogWeatherAndRejectsBadUpdateWithTouch()
{
    using namespace MapDownloadFixtures;
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto index = directory.filePath(QStringLiteral("index.gz"));
    const auto archive = directory.filePath(QStringLiteral("weather.zip"));
    const auto installed = directory.filePath(QStringLiteral("Test_country.tifsqlite"));
    QFile fixture(QStringLiteral(OSMLIN_WEATHER_FIXTURE));
    QVERIFY(fixture.open(QIODevice::ReadOnly));
    const auto data = fixture.readAll();
    QVERIFY(writeFile(installed, data));
    QVERIFY(writeFile(index, archiveBytes("index.xml",
        "<osmand_regions><region type=\"weather\" name=\"Weather_Test_country.tifsqlite.zip\" timestamp=\"4102444800000\"/></osmand_regions>", true)));
    QVERIFY(writeFile(archive, archiveBytes("Weather_Test_country.tifsqlite", QByteArray("invalid"), false)));
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    MapDownloads downloads(directory.path(), QUrl::fromLocalFile(index), QUrl::fromLocalFile(archive));
    downloads.setSettings(settings);
    WeatherForecast weather(settings);
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("downloads"), QVariant::fromValue(&downloads)},
                                 {QStringLiteral("weather"), QVariant::fromValue(&weather)},
                                 {QStringLiteral("width"), 480}, {QStringLiteral("height"), 853}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window);
    window->showMaximized();
    QVERIFY(QTest::qWaitForWindowExposed(window));
    QTRY_VERIFY(window->visibility() == QWindow::Maximized || window->visibility() == QWindow::FullScreen);
    QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject *>(QStringLiteral("offlineMapsAction")), "trigger"));
    waitForLayers(window);
    QTRY_VERIFY(downloads.activity().isEmpty());
    downloads.setCatalogType(int(MapCatalog::Type::Weather));
    auto *touch = QTest::createTouchDevice();
    const auto button = [window] { return sceneItem(window->contentItem(), QStringLiteral("updateMapButton")); };
    QTRY_VERIFY(button() && button()->isVisible());
    const auto position = sceneCenter(button());
    QTest::touchEvent(window, touch).press(0, position, window);
    QTest::touchEvent(window, touch).release(0, position, window);
    QTRY_VERIFY(downloads.activity().isEmpty());
    QTRY_VERIFY(!downloads.error().isEmpty());
    auto *error = window->findChild<QObject *>(QStringLiteral("offlineMapsError"));
    QVERIFY(error);
    QTRY_COMPARE(error->property("text").toString(), downloads.error());
    QTest::qWait(500);
    saveScreenshot(window, QStringLiteral("phone-weather-update-failure.png"));
    QFile retained(installed);
    QVERIFY(retained.open(QIODevice::ReadOnly));
    QCOMPARE(retained.readAll(), data);
    const auto row = [window] { return sceneItem(window->contentItem(), QStringLiteral("offlineMapRow")); };
    QTRY_VERIFY(row() && row()->isVisible());
    const auto rowPosition = sceneCenter(row());
    QTest::touchEvent(window, touch).press(0, rowPosition, window);
    QTest::touchEvent(window, touch).release(0, rowPosition, window);
    QTRY_VERIFY(!weather.busy());
    QTRY_COMPARE(weather.times().size(), 2);
    QVERIFY2(weather.error().isEmpty(), qPrintable(weather.error()));
    delete window;
    QCoreApplication::processEvents();
}

void WeatherTest::importsCatalogWeatherAfterRestart()
{
    using namespace MapDownloadFixtures;
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto maps = directory.filePath(QStringLiteral("maps"));
    QVERIFY(QDir().mkpath(maps));
    const auto index = directory.filePath(QStringLiteral("index.gz"));
    const auto archive = directory.filePath(QStringLiteral("weather.zip"));
    const auto name = QStringLiteral("Weather_Test_country.tifsqlite.zip");
    const auto member = QByteArray("Weather_Test_country.tifsqlite");
    QFile fixture(QStringLiteral(OSMLIN_WEATHER_FIXTURE));
    QVERIFY(fixture.open(QIODevice::ReadOnly));
    const auto data = fixture.readAll();
    QVERIFY(writeFile(index, archiveBytes("index.xml",
        "<osmand_regions><region type=\"weather\" name=\"Weather_Test_country.tifsqlite.zip\"/></osmand_regions>", true)));
    QVERIFY(writeFile(archive, archiveBytes(member, data, false)));
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    {
        MapDownloads downloads(maps, QUrl::fromLocalFile(index), QUrl::fromLocalFile(archive));
        downloads.setSettings(settings);
        downloads.refresh();
        QTRY_VERIFY(downloads.activity().isEmpty());
        downloads.download(name);
        QTRY_VERIFY(downloads.activity().isEmpty());
        QVERIFY2(downloads.error().isEmpty(), qPrintable(downloads.error()));
        WeatherForecast weather(settings);
        QVERIFY(weather.openForecast(QUrl::fromLocalFile(QDir(maps).filePath(QStringLiteral("Test_country.tifsqlite"))), false));
        QTRY_VERIFY(!weather.busy());
        QVERIFY2(weather.error().isEmpty(), qPrintable(weather.error()));
        QCOMPARE(weather.times().size(), 2);
        QVERIFY(writeFile(archive, archiveBytes(member, QByteArray("invalid"), false)));
        downloads.download(name);
        QTRY_VERIFY(downloads.activity().isEmpty());
        QVERIFY(!downloads.error().isEmpty());
        QCOMPARE(weather.times().size(), 2);
    }
    WeatherForecast restored(settings);
    QTRY_VERIFY(!restored.busy());
    QVERIFY2(restored.error().isEmpty(), qPrintable(restored.error()));
    QCOMPARE(restored.times().size(), 2);
}

void WeatherTest::replacesOpenCatalogWeatherSafely()
{
    using namespace MapDownloadFixtures;
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto maps = directory.filePath(QStringLiteral("maps"));
    QVERIFY(QDir().mkpath(maps));
    const auto index = directory.filePath(QStringLiteral("index.gz"));
    const auto archive = directory.filePath(QStringLiteral("weather.zip"));
    const auto name = QStringLiteral("Weather_Test_country.tifsqlite.zip");
    const auto member = QByteArray("Weather_Test_country.tifsqlite");
    const auto installed = QDir(maps).filePath(QStringLiteral("Test_country.tifsqlite"));
    QFile fixture(QStringLiteral(OSMLIN_WEATHER_FIXTURE));
    QVERIFY(fixture.open(QIODevice::ReadOnly));
    const auto original = fixture.readAll();
    QVERIFY(writeFile(index, archiveBytes("index.xml",
        "<osmand_regions><region type=\"weather\" name=\"Weather_Test_country.tifsqlite.zip\"/></osmand_regions>", true)));
    QVERIFY(writeFile(archive, archiveBytes(member, original, false)));
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    {
        MapDownloads downloads(maps, QUrl::fromLocalFile(index), QUrl::fromLocalFile(archive));
        downloads.setSettings(settings);
        WeatherForecast weather(settings);
        downloads.setWeatherReplacementHooks([&](const QUrl &file) { return weather.beginCatalogReplacement(file); },
                                             [&](bool installedOk) { weather.finishCatalogReplacement(installedOk); });
        downloads.refresh();
        QTRY_VERIFY(downloads.activity().isEmpty());
        downloads.download(name);
        QTRY_VERIFY(downloads.activity().isEmpty());
        QVERIFY2(downloads.error().isEmpty(), qPrintable(downloads.error()));
        QVERIFY(weather.openForecast(QUrl::fromLocalFile(installed), false));
        QTRY_VERIFY(!weather.busy());
        QCOMPARE(weather.times().size(), 2);

        const auto candidate = directory.filePath(QStringLiteral("candidate.tifsqlite"));
        QVERIFY(writeFile(candidate, original));
        {
            const auto connection = QStringLiteral("weather-replacement-fixture");
            const auto remove = qScopeGuard([&] { QSqlDatabase::removeDatabase(connection); });
            auto db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connection);
            db.setDatabaseName(candidate);
            QVERIFY(db.open());
            QSqlQuery query(db);
            QVERIFY(query.exec(QStringLiteral("ALTER TABLE tiles ADD COLUMN source TEXT")));
            QVERIFY(query.exec(QStringLiteral("UPDATE tiles SET source='ecmwf'")));
        }
        QFile bad(candidate);
        QVERIFY(bad.open(QIODevice::ReadOnly));
        QVERIFY(writeFile(archive, archiveBytes(member, bad.readAll(), false)));
        downloads.download(name);
        QTRY_VERIFY(downloads.activity().isEmpty());
        QVERIFY(!downloads.error().isEmpty());
        QCOMPARE(weather.times().size(), 2);
        QFile preserved(installed);
        QVERIFY(preserved.open(QIODevice::ReadOnly));
        QCOMPARE(preserved.readAll(), original);
        preserved.close();

        {
            const auto connection = QStringLiteral("weather-success-fixture");
            const auto remove = qScopeGuard([&] { QSqlDatabase::removeDatabase(connection); });
            auto db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connection);
            db.setDatabaseName(candidate);
            QVERIFY(db.open());
            QSqlQuery query(db);
            QVERIFY(query.exec(QStringLiteral("UPDATE tiles SET source='gfs'")));
            QVERIFY(query.exec(QStringLiteral("DELETE FROM tiles WHERE forecastdate=(SELECT MAX(forecastdate) FROM tiles)")));
        }
        QFile good(candidate);
        QVERIFY(good.open(QIODevice::ReadOnly));
        QVERIFY(writeFile(archive, archiveBytes(member, good.readAll(), false)));
        downloads.download(name);
        QTRY_VERIFY(downloads.activity().isEmpty());
        QVERIFY2(downloads.error().isEmpty(), qPrintable(downloads.error()));
        QCOMPARE(weather.times().size(), 1);
        QCOMPARE(settings.value(QStringLiteral("weather/file")).toString(), QFileInfo(installed).canonicalFilePath());
    }
    WeatherForecast restored(settings);
    QTRY_VERIFY(!restored.busy());
    QVERIFY2(restored.error().isEmpty(), qPrintable(restored.error()));
    QCOMPARE(restored.times().size(), 1);
}

void WeatherTest::separatesWeatherPackageSources()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto path = directory.filePath(QStringLiteral("mixed.tifsqlite"));
    QVERIFY(QFile::copy(QStringLiteral(OSMLIN_WEATHER_FIXTURE), path));
    {
        const auto connection = QStringLiteral("mixed-weather-fixture");
        const auto remove = qScopeGuard([&] { QSqlDatabase::removeDatabase(connection); });
        auto db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connection);
        db.setDatabaseName(path);
        QVERIFY(db.open());
        QSqlQuery query(db);
        QVERIFY(query.exec(QStringLiteral("ALTER TABLE tiles ADD COLUMN source TEXT")));
        QVERIFY(query.exec(QStringLiteral("UPDATE tiles SET source='gfs'")));
        QVERIFY(query.exec(QStringLiteral("UPDATE tiles SET source='ecmwf' WHERE forecastdate=(SELECT MAX(forecastdate) FROM tiles)")));
    }
    QSettings settings(directory.filePath(QStringLiteral("weather.ini")), QSettings::IniFormat);
    WeatherForecast weather(settings);
    QVERIFY(weather.openForecast(QUrl::fromLocalFile(path), false));
    QTRY_VERIFY(!weather.busy());
    QVERIFY2(weather.error().isEmpty(), qPrintable(weather.error()));
    QCOMPARE(weather.times().size(), 1);
    QCOMPARE(weather.times().first().toDateTime().toMSecsSinceEpoch(), 1742472000000LL);
    QVERIFY(weather.openForecast(QUrl::fromLocalFile(path), true));
    QTRY_VERIFY(!weather.busy());
    QVERIFY2(!weather.error().isEmpty(), "An unaligned ECMWF frame must not replace the GFS forecast");
    QCOMPARE(weather.times().first().toDateTime().toMSecsSinceEpoch(), 1742472000000LL);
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

void WeatherTest::preservesWeatherTileRequestCachePolicy()
{
    using Manager = OsmAnd::WeatherTileResourcesManager;
    Manager::TileRequest request;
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

    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("weather.ini")), QSettings::IniFormat);
    WeatherForecast weather(settings);
    QVERIFY(weather.openForecast(QUrl::fromLocalFile(QStringLiteral(OSMLIN_WEATHER_FIXTURE)), false));
    QTRY_VERIFY(!weather.busy());
    QVERIFY2(weather.error().isEmpty(), qPrintable(weather.error()));
    const auto layer = weather.layer();
    QVERIFY(layer.resources);
    QVERIFY(!layer.resources->networkAccessAllowed);

    request.weatherType = OsmAnd::WeatherType::Contour;
    request.dateTimeFirst = layer.time;
    request.zoom = layer.resources->getGeoTileZoom();
    request.tileId = OsmAnd::TileId::fromXY(0, 0);
    request.bands = {WeatherForecast::Temperature};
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

    // Exercise the cache policy independently of the imported manager's
    // networkAccessAllowed guard. The non-cache request is a positive control.
    const auto client = std::make_shared<CountingWeatherClient>();
    auto online = std::make_shared<Manager>(layer.resources->getBandSettings(),
                                            directory.path(), QString{}, 256, 1.0f, client);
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
    map->restoreMaps({QUrl::fromLocalFile(QStringLiteral(OSMLIN_TEST_MAP))}, {24.159547, 56.92607}, 7);
    QTRY_VERIFY(map->mapAvailable());
    QTest::qWait(400);

    const auto open = window->findChild<QObject *>(QStringLiteral("weatherAction"));
    auto *dialog = window->findChild<QObject *>(QStringLiteral("weatherForecastDialog"));
    QVERIFY(open && dialog);
    const auto openDialog = [&] {
        QVERIFY(QMetaObject::invokeMethod(open, "trigger"));
        QTRY_VERIFY(dialog->property("opened").toBool());
        waitForLayers(window);
    };
    const auto closeDialog = [&] {
        QVERIFY(QMetaObject::invokeMethod(dialog, "close"));
        QTRY_VERIFY(!dialog->property("visible").toBool());
        waitForLayers(window);
    };
    QColor plain;
    QTRY_VERIFY((plain = changedMapPixel(window)).isValid());
    openDialog();
    QVariant loaded;
    const QUrl source = QUrl::fromLocalFile(QStringLiteral(OSMLIN_WEATHER_FIXTURE));
    QVERIFY(QMetaObject::invokeMethod(dialog, "useForecast", Q_RETURN_ARG(QVariant, loaded),
                                      Q_ARG(QVariant, QVariant::fromValue(source))));
    QVERIFY(loaded.toBool());
    QTRY_VERIFY(!weather.busy());
    QVERIFY2(weather.error().isEmpty(), qPrintable(weather.error()));
    waitForLayers(window);
    auto *stale = sceneItem(window->contentItem(), QStringLiteral("staleWeatherForecast"));
    QVERIFY(stale && stale->isVisible());
    saveScreenshot(window, QStringLiteral("phone-weather-controls.png"));
    closeDialog();
    QTRY_VERIFY_WITH_TIMEOUT(changedMapPixel(window, plain).isValid(), 12000);
    QTest::qWait(300);
    QColor first;
    QTRY_VERIFY((first = changedMapPixel(window, plain)).isValid());
    saveScreenshot(window, QStringLiteral("phone-weather-temperature.png"));

    openDialog();
    auto *touch = QTest::createTouchDevice();
    const auto tap = [&](const char *name) {
        auto *item = sceneItem(window->contentItem(), QString::fromLatin1(name));
        QVERIFY2(item && item->isVisible(), name);
        revealControl(item);
        const auto point = sceneCenter(item);
        QTest::touchEvent(window, touch).press(0, point, window);
        QTest::touchEvent(window, touch).release(0, point, window);
    };
    tap("weatherUnit");
    auto *unit = sceneItem(window->contentItem(), QStringLiteral("weatherUnit"));
    QVERIFY(unit);
    QTRY_VERIFY(unit->property("popup").value<QObject *>()->property("visible").toBool());
    QTest::keyClick(window, Qt::Key_End);
    QTest::keyClick(window, Qt::Key_Return);
    QTRY_COMPARE(weather.unitChoice(WeatherForecast::Temperature), QStringLiteral("°F"));
    tap("nextForecastTime");
    QTRY_COMPARE(weather.selectedTime(), 1);
    closeDialog();
    QTRY_VERIFY_WITH_TIMEOUT(changedMapPixel(window, plain, first).isValid(), 12000);

    openDialog();
    tap("weatherBand");
    auto *band = sceneItem(window->contentItem(), QStringLiteral("weatherBand"));
    QVERIFY(band);
    QTRY_VERIFY(band->property("popup").value<QObject *>()->property("visible").toBool());
    QTest::keyClick(window, Qt::Key_Home);
    QTest::keyClick(window, Qt::Key_Return);
    QTRY_COMPARE(weather.band(), WeatherForecast::Off);
    closeDialog();
    QTRY_COMPARE(changedMapPixel(window), plain);

    openDialog();
    tap("weatherContourBand");
    auto *contours = sceneItem(window->contentItem(), QStringLiteral("weatherContourBand"));
    QVERIFY(contours);
    auto *contourPopup = contours->property("popup").value<QObject *>();
    QVERIFY(contourPopup);
    QTRY_VERIFY(contourPopup->property("visible").toBool());
    auto *off = sceneItem(window->contentItem(), QStringLiteral("weatherContourOption-0"));
    QVERIFY(off && off->property("checked").toBool());
    saveScreenshot(window, QStringLiteral("phone-weather-contour-menu.png"));
    tap("weatherContourOption-2");
    QTRY_COMPARE(weather.contourBand(), WeatherForecast::Temperature);
    QTRY_VERIFY(!contourPopup->property("visible").toBool());
    QCOMPARE(weather.layer().band, WeatherForecast::Off);
    QCOMPARE(weather.layer().contourUnit, QStringLiteral("°F"));
    QVERIFY(weather.layer().resources);
    auto *transparency = sceneItem(window->contentItem(), QStringLiteral("weatherContourTransparency"));
    QVERIFY(transparency && transparency->isVisible());
    QCOMPARE(transparency->property("value").toInt(), 50);
    revealControl(transparency);
    transparency->forceActiveFocus();
    QTRY_VERIFY(transparency->hasActiveFocus());
    QTest::keyClick(window, Qt::Key_Right);
    QTRY_COMPARE(transparency->property("value").toInt(), 51);
    QVERIFY(qAbs(weather.contourOpacity() - 0.49f) < 0.001f);
    saveScreenshot(window, QStringLiteral("phone-weather-contour-controls.png"));
    closeDialog();
    QTRY_VERIFY_WITH_TIMEOUT(!weather.layer().resources->getBandSettings()
                                  .value(WeatherForecast::Temperature)->contourLevels.isEmpty(), 12000);
    weather.setContourBand(WeatherForecast::Off);
    QTRY_VERIFY(!weather.layer().resources);
}
