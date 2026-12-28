#include <OsmAndCore/QtExtensions.h>
#include <gdal_priv.h>

#include "mapview/plugins/PluginTest.h"
#include "mapview/TerrainGeoTiffFixture.h"
#include "fixtures/MapDownloadFixtures.h"
#include "offline-maps/MapDownloads.h"
#include "map/MapView.h"
#include "places/MapMarkers.h"
#include "tracks/Tracks.h"
#include "weather/WeatherForecast.h"
#include "plugins/PluginPackages.h"
#include "mapview/plugins/PluginPackageTestSupport.h"
#include "routing/announcements/RecordedVoice.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHostAddress>
#include <QJsonDocument>
#include <QPointer>
#include <QScopeGuard>
#include <QSettings>
#include <QSignalSpy>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QtTest>


using PluginPackageTestSupport::writeBytes;
using MapViewTestSupport::writeTerrainGeoTiff;

namespace {

bool writePluginCatalog(const QTemporaryDir &directory)
{
    return writeBytes(directory.filePath(QStringLiteral("index.gz")),
                      MapDownloadFixtures::archiveBytes("index.xml", "<osmand_regions/>", true));
}

void servePluginFeed(QTcpServer &server, const QByteArray &payload, const QByteArray &feed)
{
    QObject::connect(&server, &QTcpServer::newConnection, &server, [&server, &payload, feed] {
        auto *socket = server.nextPendingConnection();
        QObject::connect(socket, &QTcpSocket::readyRead, socket, [&payload, feed, socket] {
            if (!socket->canReadLine())
                return;
            const auto request = socket->readLine();
            socket->readAll();
            const auto body = request.startsWith("GET /index.json ") ? feed : payload;
            socket->write("HTTP/1.1 200 OK\r\nConnection: close\r\nContent-Length: "
                          + QByteArray::number(body.size()) + "\r\n\r\n" + body);
            socket->disconnectFromHost();
        });
    });
}

struct PluginFeedFixture
{
    explicit PluginFeedFixture(const QTemporaryDir &directory)
        : settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat),
          downloads(directory.filePath(QStringLiteral("maps")),
                    QUrl::fromLocalFile(directory.filePath(QStringLiteral("index.gz")))),
          plugins(directory.filePath(QStringLiteral("packages")))
    {
        downloads.setSettings(settings);
        plugins.restoreEnabledStyles(map, settings, nullptr, nullptr, &downloads);
    }

    QSettings settings;
    MapDownloads downloads;
    MapView map;
    PluginPackages plugins;
};
}

void PluginTest::downloadsPluginFeedFont()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QVERIFY(writePluginCatalog(directory));
    PluginFeedFixture fixture(directory);
    QFile input(QStringLiteral("/usr/share/fonts/urw-base35/URWBookman-Light.otf"));
    QVERIFY2(input.open(QIODevice::ReadOnly), "The OpenType fixture is required.");
    const auto good = input.readAll();
    QByteArray payload = MapDownloadFixtures::archiveBytes("font.otf", good, false);
    QTcpServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    servePluginFeed(server, payload, QByteArrayLiteral(R"({"fonts":[{"file":"font.otf.zip","url":"http://127.0.0.1:)")
        + QByteArray::number(server.serverPort()) + QByteArrayLiteral(R"(/font.zip"}]})"));
    const auto manifest = QStringLiteral(
        R"({"version":3,"items":[{"type":"PLUGIN","pluginId":"example.font","name":{"":"Fonts"},"regionsJson":[)"
        R"({"path":"region","name":{"":"Region"},"type":"fonts","items-url":{"url":"http://127.0.0.1:%1/index.json",)"
        R"("format":"json","items-path":"fonts","mapping":{"filename":"@file","downloadurl":"@url"}}}]}]})")
        .arg(server.serverPort()).toUtf8();
    const auto package = directory.filePath(QStringLiteral("feed.osf"));
    QVERIFY(writeBytes(package, MapDownloadFixtures::archiveBytes({{"items.json", manifest}})));
    QVERIFY(fixture.plugins.importPackage(QUrl::fromLocalFile(package)));
    QVERIFY2(fixture.plugins.setStylePluginEnabled(QStringLiteral("example.font"), true), qPrintable(fixture.plugins.error()));
    fixture.downloads.setCatalogType(int(MapCatalog::Type::Font));
    const auto name = QStringLiteral("plugin-%1-font.otf").arg(QString::fromLatin1(
        QCryptographicHash::hash(QByteArrayLiteral("plugin:example.font/region/font.otf.zip"),
                                 QCryptographicHash::Sha256).toHex().left(24)));
    QTRY_VERIFY(!fixture.downloads.itemDetails(name).isEmpty());
    fixture.downloads.download(name);
    QTRY_VERIFY(fixture.downloads.activity().isEmpty());
    QVERIFY2(fixture.downloads.error().isEmpty(), qPrintable(fixture.downloads.error()));
    QFile installed(directory.filePath(QStringLiteral("maps/") + name));
    QVERIFY(installed.open(QIODevice::ReadOnly));
    QCOMPARE(installed.readAll(), good);
    installed.close();
    payload = MapDownloadFixtures::archiveBytes("font.otf", "invalid", false);
    fixture.downloads.download(name);
    QTRY_VERIFY(fixture.downloads.activity().isEmpty());
    QVERIFY(!fixture.downloads.error().isEmpty());
    QVERIFY(installed.open(QIODevice::ReadOnly));
    QCOMPARE(installed.readAll(), good);
    QVERIFY(fixture.plugins.setStylePluginEnabled(QStringLiteral("example.font"), false));
    QVERIFY(QFile::exists(installed.fileName()));
}

static void serveVoiceFeed(QTcpServer &server, const QByteArray &payload)
{
    QObject::connect(&server, &QTcpServer::newConnection, &server, [&] {
        auto *socket = server.nextPendingConnection();
        QObject::connect(socket, &QTcpSocket::readyRead, socket, [&, socket] {
            if (!socket->canReadLine())
                return;
            const auto request = socket->readLine();
            socket->readAll();
            const auto feed = QByteArrayLiteral(R"({"voice":[{"file":"en_0.voice.zip","url":"http://127.0.0.1:)")
                + QByteArray::number(server.serverPort()) + QByteArrayLiteral(R"(/voice.zip"}]})");
            const auto body = request.startsWith("GET /index.json ") ? feed : payload;
            socket->write("HTTP/1.1 200 OK\r\nConnection: close\r\nContent-Length: "
                          + QByteArray::number(body.size()) + "\r\n\r\n" + body);
            socket->disconnectFromHost();
        });
    });
}

static QByteArray voicePackage(const QByteArray &audio)
{
    return MapDownloadFixtures::archiveBytes({{"en_tts.js", "function setMode(m){} function setMetricConst(m){} "
                                                           "function turn(){return 'turn.ogg';}"},
                                              {"turn.ogg", audio}});
}

void PluginTest::downloadsPluginFeedVoice()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QVERIFY(writePluginCatalog(directory));
    PluginFeedFixture fixture(directory);
    QFile clip(QStringLiteral(OSMLIN_VOICE_TEST_OGG));
    QVERIFY(clip.open(QIODevice::ReadOnly));
    const auto audio = clip.readAll();
    QVERIFY(!audio.isEmpty());
    const auto good = voicePackage(audio);
    QByteArray payload = good;
    QTcpServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    serveVoiceFeed(server, payload);
    const auto manifest = QStringLiteral(
        R"({"version":3,"items":[{"type":"PLUGIN","pluginId":"example.voice","name":{"":"Voices"},"regionsJson":[)"
        R"({"path":"region","name":{"":"Region"},"type":"voice","items-url":{"url":"http://127.0.0.1:%1/index.json",)"
        R"("format":"json","items-path":"voice","mapping":{"filename":"@file","downloadurl":"@url"}}}]}]})")
        .arg(server.serverPort()).toUtf8();
    const auto package = directory.filePath(QStringLiteral("feed.osf"));
    QVERIFY(writeBytes(package, MapDownloadFixtures::archiveBytes({{"items.json", manifest}})));
    const auto independent = MapDownloadFixtures::archiveBytes({
        {"de_tts.js", "function turn(){return 'turn.ogg';}"}, {"turn.ogg", "independent"}});
    QVERIFY(QDir().mkpath(directory.filePath(QStringLiteral("maps"))));
    const auto independentPath = directory.filePath(QStringLiteral("maps/de_0.voice.zip"));
    QVERIFY(writeBytes(independentPath, independent));
    QVERIFY(fixture.plugins.importPackage(QUrl::fromLocalFile(package)));
    QVERIFY2(fixture.plugins.setStylePluginEnabled(QStringLiteral("example.voice"), true), qPrintable(fixture.plugins.error()));
    fixture.downloads.setCatalogType(int(MapCatalog::Type::Voice));
    const auto name = QStringLiteral("en_0.voice.zip");
    QTRY_VERIFY(!fixture.downloads.itemDetails(name).isEmpty());
    RecordedVoice player(directory.filePath(QStringLiteral("maps")));
    QVERIFY(!player.providers().contains(name));
    QVERIFY(player.providers().contains(QStringLiteral("de_0.voice.zip")));
    fixture.downloads.download(name);
    QTRY_VERIFY(fixture.downloads.activity().isEmpty());
    QVERIFY2(fixture.downloads.error().isEmpty(), qPrintable(fixture.downloads.error()));
    QFile installed(directory.filePath(QStringLiteral("maps/") + name));
    QVERIFY(installed.open(QIODevice::ReadOnly));
    QCOMPARE(installed.readAll(), good);
    installed.close();
    QVERIFY(player.providers().contains(name));
    QVERIFY(player.providers().contains(QStringLiteral("de_0.voice.zip")));
    QVERIFY(player.turn(name, QStringLiteral("left"), 30, false, QStringLiteral("km-m")));
    player.stop();
    payload = MapDownloadFixtures::archiveBytes("other.txt", "invalid", false);
    fixture.downloads.download(name);
    QTRY_VERIFY(fixture.downloads.activity().isEmpty());
    QVERIFY(!fixture.downloads.error().isEmpty());
    QVERIFY(installed.open(QIODevice::ReadOnly));
    QCOMPARE(installed.readAll(), good);
    QFile independentFile(independentPath);
    QVERIFY(independentFile.open(QIODevice::ReadOnly));
    QCOMPARE(independentFile.readAll(), independent);
    QVERIFY(player.providers().contains(QStringLiteral("de_0.voice.zip")));
    QVERIFY(fixture.plugins.setStylePluginEnabled(QStringLiteral("example.voice"), false));
    QVERIFY(QFile::exists(installed.fileName()));
}

void PluginTest::downloadsPluginFeedWeather()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QVERIFY(writePluginCatalog(directory));
    PluginFeedFixture fixture(directory);
    QFile input(QStringLiteral(OSMLIN_WEATHER_FIXTURE));
    QVERIFY(input.open(QIODevice::ReadOnly));
    const auto good = input.readAll();
    const auto member = QByteArrayLiteral("Weather_Test_country.tifsqlite");
    QByteArray payload = MapDownloadFixtures::archiveBytes(member, good, false);
    QTcpServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    servePluginFeed(server, payload, QByteArrayLiteral(R"({"forecasts":[{"file":"Weather_Test_country.tifsqlite.zip","url":"http://127.0.0.1:)")
        + QByteArray::number(server.serverPort()) + QByteArrayLiteral(R"(/weather.zip"}]})"));
    const auto manifest = QStringLiteral(
        R"({"version":3,"items":[{"type":"PLUGIN","pluginId":"example.weather","name":{"":"Weather"},"regionsJson":[)"
        R"({"path":"region","name":{"":"Region"},"type":"weather","items-url":{"url":"http://127.0.0.1:%1/index.json",)"
        R"("format":"json","items-path":"forecasts","mapping":{"filename":"@file","downloadurl":"@url"}}}]}]})")
        .arg(server.serverPort()).toUtf8();
    const auto package = directory.filePath(QStringLiteral("feed.osf"));
    QVERIFY(writeBytes(package, MapDownloadFixtures::archiveBytes({{"items.json", manifest}})));
    WeatherForecast weather(fixture.settings);
    fixture.downloads.setWeatherReplacementHooks(
        [&weather](const QUrl &file) { return weather.beginCatalogReplacement(file); },
        [&weather](bool installedOk) { weather.finishCatalogReplacement(installedOk); });
    QVERIFY(fixture.plugins.importPackage(QUrl::fromLocalFile(package)));
    QVERIFY2(fixture.plugins.setStylePluginEnabled(QStringLiteral("example.weather"), true), qPrintable(fixture.plugins.error()));
    fixture.downloads.setCatalogType(int(MapCatalog::Type::Weather));
    const auto name = QStringLiteral("plugin-%1-Weather_Test_country.tifsqlite").arg(QString::fromLatin1(
        QCryptographicHash::hash(QByteArrayLiteral("plugin:example.weather/region/Weather_Test_country.tifsqlite.zip"),
                                 QCryptographicHash::Sha256).toHex().left(24)));
    QTRY_VERIFY(!fixture.downloads.itemDetails(name).isEmpty());
    fixture.downloads.download(name);
    QTRY_VERIFY(fixture.downloads.activity().isEmpty());
    QVERIFY2(fixture.downloads.error().isEmpty(), qPrintable(fixture.downloads.error()));
    QFile installed(directory.filePath(QStringLiteral("maps/") + name));
    QVERIFY(installed.open(QIODevice::ReadOnly));
    QCOMPARE(installed.readAll(), good);
    installed.close();
    QVERIFY(weather.openForecast(QUrl::fromLocalFile(installed.fileName()), false));
    QTRY_VERIFY(!weather.busy());
    QVERIFY2(weather.error().isEmpty(), qPrintable(weather.error()));
    QCOMPARE(weather.times().size(), 2);
    payload = MapDownloadFixtures::archiveBytes(member, "invalid", false);
    fixture.downloads.download(name);
    QTRY_VERIFY(fixture.downloads.activity().isEmpty());
    QVERIFY(!fixture.downloads.error().isEmpty());
    QVERIFY(installed.open(QIODevice::ReadOnly));
    QCOMPARE(installed.readAll(), good);
    QTRY_VERIFY(!weather.busy());
    QCOMPARE(weather.times().size(), 2);
    QVERIFY(fixture.plugins.setStylePluginEnabled(QStringLiteral("example.weather"), false));
    QVERIFY(QFile::exists(installed.fileName()));
}

void PluginTest::downloadsPluginFeedStarMap()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QVERIFY(writePluginCatalog(directory));
    PluginFeedFixture fixture(directory);
    const auto source = directory.filePath(QStringLiteral("source.stardb"));
    {
        const auto remove = qScopeGuard([] { QSqlDatabase::removeDatabase(QStringLiteral("plugin-star-fixture")); });
        auto db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), QStringLiteral("plugin-star-fixture"));
        db.setDatabaseName(source);
        QVERIFY(db.open());
        QSqlQuery query(db);
        QVERIFY(query.exec(QStringLiteral("CREATE TABLE Objects (name TEXT, ra REAL, dec REAL, mag REAL, type TEXT)")));
        QVERIFY(query.exec(QStringLiteral("INSERT INTO Objects VALUES ('Sirius', 6.75, -16.7, -1.4, 'star')")));
    }
    QFile input(source);
    QVERIFY(input.open(QIODevice::ReadOnly));
    const auto good = input.readAll();
    QByteArray payload = MapDownloadFixtures::archiveBytes("stars.stardb", good, true);
    QTcpServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    servePluginFeed(server, payload, QByteArrayLiteral(R"({"catalogs":[{"file":"stars.stardb.gz","url":"http://127.0.0.1:)")
        + QByteArray::number(server.serverPort()) + QByteArrayLiteral(R"(/stars.gz"}]})"));
    const auto manifest = QStringLiteral(
        R"({"version":3,"items":[{"type":"PLUGIN","pluginId":"example.stars","name":{"":"Stars"},"regionsJson":[)"
        R"({"path":"sky","name":{"":"Sky"},"type":"starmap","items-url":{"url":"http://127.0.0.1:%1/index.json",)"
        R"("format":"json","items-path":"catalogs","mapping":{"filename":"@file","downloadurl":"@url"}}}]}]})")
        .arg(server.serverPort()).toUtf8();
    const auto package = directory.filePath(QStringLiteral("feed.osf"));
    QVERIFY(writeBytes(package, MapDownloadFixtures::archiveBytes({{"items.json", manifest}})));
    QVERIFY(fixture.plugins.importPackage(QUrl::fromLocalFile(package)));
    QVERIFY2(fixture.plugins.setStylePluginEnabled(QStringLiteral("example.stars"), true), qPrintable(fixture.plugins.error()));
    fixture.downloads.setCatalogType(int(MapCatalog::Type::StarMap));
    const auto name = QStringLiteral("plugin-%1-stars.stardb").arg(QString::fromLatin1(
        QCryptographicHash::hash(QByteArrayLiteral("plugin:example.stars/sky/stars.stardb.gz"),
                                 QCryptographicHash::Sha256).toHex().left(24)));
    QTRY_VERIFY(!fixture.downloads.itemDetails(name).isEmpty());
    fixture.downloads.download(name);
    QTRY_VERIFY(fixture.downloads.activity().isEmpty());
    QVERIFY2(fixture.downloads.error().isEmpty(), qPrintable(fixture.downloads.error()));
    QFile installed(directory.filePath(QStringLiteral("maps/") + name));
    QVERIFY(installed.open(QIODevice::ReadOnly));
    QCOMPARE(installed.readAll(), good);
    installed.close();
    payload = MapDownloadFixtures::archiveBytes("stars.stardb", "invalid", true);
    fixture.downloads.download(name);
    QTRY_VERIFY(fixture.downloads.activity().isEmpty());
    QVERIFY(!fixture.downloads.error().isEmpty());
    QVERIFY(installed.open(QIODevice::ReadOnly));
    QCOMPARE(installed.readAll(), good);
    QVERIFY(fixture.plugins.setStylePluginEnabled(QStringLiteral("example.stars"), false));
    QVERIFY(QFile::exists(installed.fileName()));
}

void PluginTest::downloadsPluginFeedGeoTiff()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QVERIFY(writePluginCatalog(directory));
    PluginFeedFixture fixture(directory);
    GDALAllRegister();
    const auto path = directory.filePath(QStringLiteral("source.tif"));
    double transform[] = {0, 10, 0, 0, 0, -10};
    writeTerrainGeoTiff(path, 4, transform);
    if (QTest::currentTestFailed())
        return;
    QFile input(path);
    QVERIFY(input.open(QIODevice::ReadOnly));
    const auto good = input.readAll();
    QVERIFY(!good.isEmpty());
    QByteArray payload = good;
    QTcpServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    servePluginFeed(server, payload, QByteArrayLiteral(R"({"tiles":[{"file":"terrain.tif","url":"http://127.0.0.1:)")
        + QByteArray::number(server.serverPort()) + QByteArrayLiteral(R"(/terrain.tif"}]})"));
    const auto manifest = QStringLiteral(
        R"({"version":3,"items":[{"type":"PLUGIN","pluginId":"example.elevation","name":{"":"Elevation"},"regionsJson":[)"
        R"({"path":"region","name":{"":"Region"},"type":"geotiff","items-url":{"url":"http://127.0.0.1:%1/index.json",)"
        R"("format":"json","items-path":"tiles","mapping":{"filename":"@file","downloadurl":"@url"}}}]}]})")
        .arg(server.serverPort()).toUtf8();
    const auto package = directory.filePath(QStringLiteral("feed.osf"));
    QVERIFY(writeBytes(package, MapDownloadFixtures::archiveBytes({{"items.json", manifest}})));
    QVERIFY(fixture.plugins.importPackage(QUrl::fromLocalFile(package)));
    QVERIFY2(fixture.plugins.setStylePluginEnabled(QStringLiteral("example.elevation"), true), qPrintable(fixture.plugins.error()));
    fixture.downloads.setCatalogType(int(MapCatalog::Type::GeoTiff));
    const auto name = QStringLiteral("plugin-%1-terrain.tif").arg(QString::fromLatin1(
        QCryptographicHash::hash(QByteArrayLiteral("plugin:example.elevation/region/terrain.tif"),
                                 QCryptographicHash::Sha256).toHex().left(24)));
    QTRY_VERIFY(!fixture.downloads.itemDetails(name).isEmpty());
    fixture.downloads.download(name);
    QTRY_VERIFY(fixture.downloads.activity().isEmpty());
    QVERIFY2(fixture.downloads.error().isEmpty(), qPrintable(fixture.downloads.error()));
    QFile installed(directory.filePath(QStringLiteral("maps/") + name));
    QVERIFY(installed.open(QIODevice::ReadOnly));
    QCOMPARE(installed.readAll(), good);
    installed.close();
    payload = "invalid GeoTIFF";
    fixture.downloads.download(name);
    QTRY_VERIFY(fixture.downloads.activity().isEmpty());
    QVERIFY(!fixture.downloads.error().isEmpty());
    QVERIFY(installed.open(QIODevice::ReadOnly));
    QCOMPARE(installed.readAll(), good);
    QVERIFY(fixture.plugins.setStylePluginEnabled(QStringLiteral("example.elevation"), false));
    QVERIFY(QFile::exists(installed.fileName()));
}

static void serveEditableGpxFeed(QTcpServer &server, const QByteArray &payload, const bool &badFeed)
{
    QObject::connect(&server, &QTcpServer::newConnection, &server, [&] {
        auto *socket = server.nextPendingConnection();
        QObject::connect(socket, &QTcpSocket::readyRead, socket, [&, socket] {
            if (!socket->canReadLine())
                return;
            const auto request = socket->readLine();
            socket->readAll();
            const auto feed = QByteArrayLiteral(R"({"tracks":[{"file":"walk.gpx","title":"Walk","url":"http://127.0.0.1:)")
                + QByteArray::number(server.serverPort()) + QByteArrayLiteral(R"(/walk.gpx","hidden":"false"},{"file":"hidden.gpx","title":"Hidden","url":"http://127.0.0.1:)")
                + QByteArray::number(server.serverPort()) + QByteArrayLiteral(R"(/hidden.gpx","hidden":"TRUE"}]})");
            const auto body = request.startsWith("GET /index.json ")
                ? (badFeed ? QByteArrayLiteral("invalid") : feed) : payload;
            socket->write("HTTP/1.1 200 OK\r\nConnection: close\r\nContent-Length: "
                          + QByteArray::number(body.size()) + "\r\n\r\n" + body);
            socket->disconnectFromHost();
        });
    });
}

void PluginTest::downloadsPluginFeedGpx()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QByteArray good("<gpx version=\"1.1\" creator=\"test\"><wpt lat=\"48\" lon=\"11\"/></gpx>");
    QByteArray payload = good;
    bool badFeed = false;
    QTcpServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    serveEditableGpxFeed(server, payload, badFeed);
    const auto manifest = QStringLiteral(
        R"({"version":3,"items":[{"type":"PLUGIN","pluginId":"example.gpx","name":{"":"Tracks"},"regionsJson":[)"
        R"({"path":"walks","name":{"":"Walks"},"type":"gpx","items-url":{"url":"http://127.0.0.1:%1/index.json",)"
        R"("format":"json","items-path":"tracks","mapping":{"filename":"@file","name":{"":"@title"},"downloadurl":"@url","isHidden":"@hidden"}}}]}]})")
        .arg(server.serverPort()).toUtf8();
    const auto package = directory.filePath(QStringLiteral("feed.osf"));
    QVERIFY(writeBytes(package, MapDownloadFixtures::archiveBytes({{"items.json", manifest}})));
    QVERIFY(writePluginCatalog(directory));
    PluginFeedFixture fixture(directory);
    QVERIFY(fixture.plugins.importPackage(QUrl::fromLocalFile(package)));
    QVERIFY2(fixture.plugins.setStylePluginEnabled(QStringLiteral("example.gpx"), true), qPrintable(fixture.plugins.error()));
    fixture.downloads.setCatalogType(int(MapCatalog::Type::Gpx));
    const auto name = QStringLiteral("plugin-%1-walk.gpx").arg(QString::fromLatin1(
        QCryptographicHash::hash(QByteArrayLiteral("plugin:example.gpx/walks/walk.gpx"),
                                 QCryptographicHash::Sha256).toHex().left(24)));
    QTRY_VERIFY(!fixture.downloads.itemDetails(name).isEmpty());
    const auto hidden = QStringLiteral("plugin-%1-hidden.gpx").arg(QString::fromLatin1(
        QCryptographicHash::hash(QByteArrayLiteral("plugin:example.gpx/walks/hidden.gpx"),
                                 QCryptographicHash::Sha256).toHex().left(24)));
    QVERIFY(fixture.downloads.itemDetails(hidden).isEmpty());
    fixture.downloads.download(name);
    QTRY_VERIFY(fixture.downloads.activity().isEmpty());
    QVERIFY2(fixture.downloads.error().isEmpty(), qPrintable(fixture.downloads.error()));
    const auto installed = directory.filePath(QStringLiteral("tracks/") + name);
    QFile file(installed);
    QVERIFY(file.open(QIODevice::ReadOnly));
    QCOMPARE(file.readAll(), good);
    file.close();
    payload = "<gpx>broken";
    fixture.downloads.download(name);
    QTRY_VERIFY(fixture.downloads.activity().isEmpty());
    QVERIFY(!fixture.downloads.error().isEmpty());
    QVERIFY(file.open(QIODevice::ReadOnly));
    QCOMPARE(file.readAll(), good);
    file.close();
    const QByteArray edited("<gpx version=\"1.1\" creator=\"personal\"><wpt lat=\"49\" lon=\"12\"/></gpx>");
    QVERIFY(writeBytes(installed, edited));
    payload = good;
    fixture.downloads.download(name);
    QTRY_VERIFY(fixture.downloads.activity().isEmpty());
    QVERIFY(!fixture.downloads.error().isEmpty());
    QVERIFY(file.open(QIODevice::ReadOnly));
    QCOMPARE(file.readAll(), edited);
    file.close();
    QVERIFY(fixture.plugins.setStylePluginEnabled(QStringLiteral("example.gpx"), false));
    QVERIFY(QFile::exists(installed));
    badFeed = true;
    QVERIFY(fixture.plugins.setStylePluginEnabled(QStringLiteral("example.gpx"), true));
    QTRY_VERIFY(!fixture.plugins.feedError().isEmpty());
    QVERIFY(QFile::exists(installed));
}

void PluginTest::cancelsPendingPluginFeedOnDisableAndDestruction()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QVERIFY(writePluginCatalog(directory));
    PluginFeedFixture fixture(directory);

    QTcpServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    QList<QPointer<QTcpSocket>> requests;
    connect(&server, &QTcpServer::newConnection, &server, [&] {
        while (server.hasPendingConnections()) {
            auto *socket = server.nextPendingConnection();
            requests.append(socket);
            connect(socket, &QTcpSocket::readyRead, socket, [socket] { socket->readAll(); });
        }
    });
    const auto manifest = QStringLiteral(
        R"({"version":3,"items":[{"type":"PLUGIN","pluginId":"example.pending","name":{"":"Pending"},"regionsJson":[)"
        R"({"path":"region","name":{"":"Region"},"type":"gpx","items-url":{"url":"http://127.0.0.1:%1/index.json",)"
        R"("format":"json","items-path":"tracks","mapping":{"filename":"@file","downloadurl":"@url"}}}]}]})")
        .arg(server.serverPort()).toUtf8();
    const auto package = directory.filePath(QStringLiteral("pending.osf"));
    QVERIFY(writeBytes(package, MapDownloadFixtures::archiveBytes({{"items.json", manifest}})));
    QVERIFY(fixture.plugins.importPackage(QUrl::fromLocalFile(package)));
    QVERIFY(fixture.plugins.setStylePluginEnabled(QStringLiteral("example.pending"), true));
    QTRY_COMPARE(requests.size(), 1);
    const auto disabledRequest = requests.constLast();
    QVERIFY(fixture.plugins.setStylePluginEnabled(QStringLiteral("example.pending"), false));
    QTRY_VERIFY(!disabledRequest || disabledRequest->state() == QAbstractSocket::UnconnectedState);

    const auto temporaryDirectory = directory.filePath(QStringLiteral("temporary-packages"));
    QVERIFY(QDir().mkpath(temporaryDirectory));
    PluginPackages *temporary = new PluginPackages(temporaryDirectory);
    temporary->restoreEnabledStyles(fixture.map, fixture.settings, nullptr, nullptr, &fixture.downloads);
    QVERIFY(temporary->importPackage(QUrl::fromLocalFile(package)));
    QVERIFY(temporary->setStylePluginEnabled(QStringLiteral("example.pending"), true));
    QTRY_COMPARE(requests.size(), 2);
    const auto destroyedRequest = requests.constLast();
    delete temporary;
    QTRY_VERIFY(!destroyedRequest || destroyedRequest->state() == QAbstractSocket::UnconnectedState);
}

void PluginTest::doesNotRestartPendingPluginFeedOnRepeatedEnable()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QVERIFY(writePluginCatalog(directory));
    PluginFeedFixture fixture(directory);

    QTcpServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    QList<QPointer<QTcpSocket>> requests;
    connect(&server, &QTcpServer::newConnection, &server, [&] {
        while (server.hasPendingConnections()) {
            auto *socket = server.nextPendingConnection();
            requests.append(socket);
            connect(socket, &QTcpSocket::readyRead, socket, [socket] { socket->readAll(); });
        }
    });
    const auto manifest = QStringLiteral(
        R"({"version":3,"items":[{"type":"PLUGIN","pluginId":"example.pending","name":{"":"Pending"},"regionsJson":[)"
        R"({"path":"region","name":{"":"Region"},"type":"gpx","items-url":{"url":"http://127.0.0.1:%1/index.json",)"
        R"("format":"json","items-path":"tracks","mapping":{"filename":"@file","downloadurl":"@url"}}},)"
        R"({"path":"region-two","name":{"":"Region two"},"type":"gpx","items-url":{"url":"http://127.0.0.1:%1/index.json",)"
        R"("format":"json","items-path":"tracks","mapping":{"filename":"@file","downloadurl":"@url"}}}]}]})")
        .arg(server.serverPort()).toUtf8();
    const auto package = directory.filePath(QStringLiteral("pending.osf"));
    QVERIFY(writeBytes(package, MapDownloadFixtures::archiveBytes({{"items.json", manifest}})));
    QVERIFY(fixture.plugins.importPackage(QUrl::fromLocalFile(package)));

    fixture.downloads.setCatalogType(int(MapCatalog::Type::Gpx));
    QSignalSpy catalogChanges(&fixture.plugins, &PluginPackages::packagesChanged);
    QVERIFY(fixture.plugins.setStylePluginEnabled(QStringLiteral("example.pending"), true));
    QTRY_COMPARE(requests.size(), 2);
    QVERIFY(fixture.plugins.setStylePluginEnabled(QStringLiteral("example.pending"), true));
    QCOMPARE(requests.size(), 2);
    QCOMPARE(catalogChanges.size(), 2);
    const auto currentRequest = requests.constLast();
    const auto firstRequest = requests.first();
    const QByteArray currentFeed = QByteArrayLiteral(
        R"({"tracks":[{"file":"current.gpx","url":"https://example.invalid/current.gpx"}]})");
    currentRequest->write("HTTP/1.1 200 OK\r\nConnection: close\r\nContent-Length: "
                          + QByteArray::number(currentFeed.size()) + "\r\n\r\n" + currentFeed);
    currentRequest->disconnectFromHost();
    QTRY_VERIFY(!currentRequest || currentRequest->state() == QAbstractSocket::UnconnectedState);
    const auto itemName = [](const QString &path, const QString &fileName) {
        return QStringLiteral("plugin-%1-%2").arg(QString::fromLatin1(
            QCryptographicHash::hash((QStringLiteral("plugin:example.pending/") + path + u'/' + fileName).toUtf8(),
                                     QCryptographicHash::Sha256).toHex().left(24)), fileName);
    };
    QTRY_VERIFY(!fixture.downloads.itemDetails(itemName(QStringLiteral("region-two"), QStringLiteral("current.gpx"))).isEmpty());
    QCOMPARE(catalogChanges.size(), 2);
    QVERIFY(fixture.plugins.setStylePluginEnabled(QStringLiteral("example.pending"), true));
    QCOMPARE(requests.size(), 2);
    QVERIFY(!fixture.downloads.itemDetails(itemName(QStringLiteral("region-two"), QStringLiteral("current.gpx"))).isEmpty());
    QVERIFY(firstRequest);
    const QByteArray firstFeed = QByteArrayLiteral(
        R"({"tracks":[{"file":"first.gpx","url":"https://example.invalid/first.gpx"}]})");
    firstRequest->write("HTTP/1.1 200 OK\r\nConnection: close\r\nContent-Length: "
                        + QByteArray::number(firstFeed.size()) + "\r\n\r\n" + firstFeed);
    firstRequest->disconnectFromHost();
    QTRY_VERIFY(!firstRequest || firstRequest->state() == QAbstractSocket::UnconnectedState);
    QTRY_VERIFY(!fixture.downloads.itemDetails(itemName(QStringLiteral("region"), QStringLiteral("first.gpx"))).isEmpty());
    QVERIFY(fixture.plugins.setStylePluginEnabled(QStringLiteral("example.pending"), true));
    QCOMPARE(requests.size(), 2);
    QVERIFY(fixture.plugins.setStylePluginEnabled(QStringLiteral("example.pending"), false));
    QCOMPARE(catalogChanges.size(), 5);
    QVERIFY(fixture.plugins.setStylePluginEnabled(QStringLiteral("example.pending"), true));
    QTRY_COMPARE(requests.size(), 4);
    QCOMPARE(catalogChanges.size(), 6);
    QVERIFY(fixture.plugins.setStylePluginEnabled(QStringLiteral("example.pending"), true));
    QCOMPARE(requests.size(), 4);
    QCOMPARE(catalogChanges.size(), 7);
    const auto reenabledRequest = requests.constLast();
    const QByteArray reenabledFeed = QByteArrayLiteral(
        R"({"tracks":[{"file":"reenabled.gpx","url":"https://example.invalid/reenabled.gpx"}]})");
    reenabledRequest->write("HTTP/1.1 200 OK\r\nConnection: close\r\nContent-Length: "
                            + QByteArray::number(reenabledFeed.size()) + "\r\n\r\n" + reenabledFeed);
    reenabledRequest->disconnectFromHost();
    QTRY_VERIFY(!reenabledRequest || reenabledRequest->state() == QAbstractSocket::UnconnectedState);
    QTRY_VERIFY(!fixture.downloads.itemDetails(itemName(QStringLiteral("region-two"), QStringLiteral("reenabled.gpx"))).isEmpty());
    QCOMPARE(catalogChanges.size(), 7);
    QVERIFY(fixture.plugins.setStylePluginEnabled(QStringLiteral("example.pending"), false));
    QCOMPARE(catalogChanges.size(), 8);
}

static void serveWalkFeed(QTcpServer &server, const QByteArray &good)
{
    QObject::connect(&server, &QTcpServer::newConnection, &server, [&] {
        auto *socket = server.nextPendingConnection();
        QObject::connect(socket, &QTcpSocket::readyRead, socket, [&, socket] {
            if (!socket->canReadLine())
                return;
            const auto request = socket->readLine();
            socket->readAll();
            const auto feed = QByteArrayLiteral(R"({"tracks":[{"file":"walk.gpx","url":"http://127.0.0.1:)")
                + QByteArray::number(server.serverPort()) + QByteArrayLiteral(R"(/walk.gpx"}]})");
            const auto body = request.startsWith("GET /index.json ") ? feed : good;
            socket->write("HTTP/1.1 200 OK\r\nConnection: close\r\nContent-Length: "
                          + QByteArray::number(body.size()) + "\r\n\r\n" + body);
            socket->disconnectFromHost();
        });
    });
}

static void writeWalkPackage(const QTcpServer &server, const QStringList &invalid, const QString &package)
{
    QString regions;
    const auto region = [&](const QString &path, const QString &subfolder) {
        QString json = QStringLiteral(R"({"path":"%1","subfolder":"%2","name":{"":"Walks"},"type":"gpx","items-url":{"url":"http://127.0.0.1:%3/index.json",)"
            R"("format":"json","items-path":"tracks","mapping":{"filename":"@file","downloadurl":"@url"}}})")
            .arg(path, QString(subfolder).replace(u'\\', QStringLiteral("\\\\"))).arg(server.serverPort());
        regions += (regions.isEmpty() ? QString() : QStringLiteral(",")) + json;
    };
    region(QStringLiteral("good"), QStringLiteral("season/walks"));
    region(QStringLiteral("linked"), QStringLiteral("linked/walks"));
    for (int i = 0; i < invalid.size(); ++i)
        region(QStringLiteral("bad%1").arg(i), invalid.at(i));
    const auto manifest = QStringLiteral(
        R"({"version":3,"items":[{"type":"PLUGIN","pluginId":"example.gpx","name":{"":"Tracks"},"regionsJson":[%1]}]})")
        .arg(regions).toUtf8();
    QVERIFY(writeBytes(package, MapDownloadFixtures::archiveBytes({{"items.json", manifest}})));
}

void PluginTest::installsPluginFeedGpxInSubfolder()
{
    const QByteArray good("<gpx version=\"1.1\" creator=\"test\"><wpt lat=\"48\" lon=\"11\"><name>Summit</name><type>Walk</type></wpt></gpx>");
    QTcpServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    serveWalkFeed(server, good);
    const auto itemName = [](const QString &path) {
        return QStringLiteral("plugin-%1-walk.gpx").arg(QString::fromLatin1(
            QCryptographicHash::hash(("plugin:example.gpx/" + path + "/walk.gpx").toUtf8(),
                                     QCryptographicHash::Sha256).toHex().left(24)));
    };
    const QStringList invalid{QStringLiteral("../escape"), QStringLiteral("/abs"), QStringLiteral("a/../b"),
                              QStringLiteral("a//b"), QStringLiteral("a\\b")};
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto package = directory.filePath(QStringLiteral("feed.osf"));
    writeWalkPackage(server, invalid, package);
    if (QTest::currentTestFailed())
        return;
    QVERIFY(writePluginCatalog(directory));
    PluginFeedFixture fixture(directory);
    QVERIFY(fixture.plugins.importPackage(QUrl::fromLocalFile(package)));
    QVERIFY2(fixture.plugins.setStylePluginEnabled(QStringLiteral("example.gpx"), true), qPrintable(fixture.plugins.error()));
    fixture.downloads.setCatalogType(int(MapCatalog::Type::Gpx));
    QTRY_VERIFY(!fixture.downloads.itemDetails(itemName(QStringLiteral("good"))).isEmpty());
    QTRY_VERIFY(!fixture.downloads.itemDetails(itemName(QStringLiteral("linked"))).isEmpty());
    for (int i = 0; i < invalid.size(); ++i)
        QVERIFY2(fixture.downloads.itemDetails(itemName(QStringLiteral("bad%1").arg(i))).isEmpty(), qPrintable(invalid.at(i)));

    fixture.downloads.download(itemName(QStringLiteral("good")));
    QTRY_VERIFY(fixture.downloads.activity().isEmpty());
    QVERIFY2(fixture.downloads.error().isEmpty(), qPrintable(fixture.downloads.error()));
    QFile file(directory.filePath(QStringLiteral("tracks/season/walks/") + itemName(QStringLiteral("good"))));
    QVERIFY(file.open(QIODevice::ReadOnly));
    QCOMPARE(file.readAll(), good);
    QVERIFY(!QFileInfo::exists(directory.filePath(QStringLiteral("tracks/") + itemName(QStringLiteral("good")))));
    const auto relativeName = QStringLiteral("season/walks/") + itemName(QStringLiteral("good"));
    Tracks tracks(directory.filePath(QStringLiteral("tracks")));
    QVERIFY(tracks.rowForFile(relativeName) >= 0);
    QVERIFY(tracks.folders().contains(QStringLiteral("season")));
    QVERIFY(tracks.folders().contains(QStringLiteral("season/walks")));
    MapMarkers markers(directory.filePath(QStringLiteral("markers.json")), nullptr, &tracks);
    QVERIFY2(markers.setWaypointCategories(relativeName, {QStringLiteral("Walk")}), qPrintable(markers.error()));
    QCOMPARE(markers.activeMarkers().size(), 1);
    QCOMPARE(markers.activeMarkers().first().name, QStringLiteral("Summit"));

    const QTemporaryDir outside;
    QVERIFY(outside.isValid());
    QVERIFY(QFile::link(outside.path(), directory.filePath(QStringLiteral("tracks/linked"))));
    fixture.downloads.download(itemName(QStringLiteral("linked")));
    QTRY_VERIFY(fixture.downloads.activity().isEmpty());
    QVERIFY(!fixture.downloads.error().isEmpty());
    QVERIFY(QDir(outside.path()).isEmpty(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden));
}

void PluginTest::marksPluginDeletedMapsDeprecated()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto manifest = QByteArrayLiteral(
        R"({"version":3,"items":[{"type":"PLUGIN","pluginId":"example.deleted","name":{"":"Maps"},"regionsJson":[)"
        R"({"path":"region","name":{"":"Region"},"type":"map","items":[)"
        R"({"filename":"Old_2.obf.zip","downloadurl":"http://127.0.0.1/old.zip","timestamp":1},)"
        R"({"filename":"Gone_2.obf.zip","type":"deleted_map","downloadurl":"http://127.0.0.1/gone.zip"}]}]}]})");
    const auto package = directory.filePath(QStringLiteral("feed.osf"));
    QVERIFY(writeBytes(package, MapDownloadFixtures::archiveBytes({{"items.json", manifest}})));
    QVERIFY(writePluginCatalog(directory));
    PluginFeedFixture fixture(directory);
    QVERIFY(fixture.plugins.importPackage(QUrl::fromLocalFile(package)));
    QVERIFY2(fixture.plugins.setStylePluginEnabled(QStringLiteral("example.deleted"), true), qPrintable(fixture.plugins.error()));
    const auto gone = QStringLiteral("plugin-%1-Gone_2.obf").arg(QString::fromLatin1(
        QCryptographicHash::hash(QByteArrayLiteral("plugin:example.deleted/region/Gone_2.obf.zip"),
                                 QCryptographicHash::Sha256).toHex().left(24)));
    QTRY_VERIFY(!fixture.downloads.itemDetails(gone).isEmpty());
    QVERIFY(fixture.downloads.itemDetails(gone).value(QStringLiteral("deprecated")).toBool());
    fixture.downloads.setCatalogType(int(MapCatalog::Type::Standard));
    fixture.downloads.enterRegion(QStringLiteral("plugin:example.deleted/region"));
    QCOMPARE(fixture.downloads.rowCount(), 1);
    fixture.downloads.download(gone);
    QVERIFY(fixture.downloads.activity().isEmpty());
}

void PluginTest::rejectsDeepPluginFeedMapping()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QTcpServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    int requests = 0;
    QByteArray body = R"({"tracks":[{"file":"walk.gpx","url":"http://example.test/walk.gpx"}]})";
    connect(&server, &QTcpServer::newConnection, &server, [&] {
        auto *socket = server.nextPendingConnection();
        connect(socket, &QTcpSocket::readyRead, socket, [&, socket] {
            if (!socket->canReadLine())
                return;
            socket->readAll();
            ++requests;
            socket->write("HTTP/1.1 200 OK\r\nConnection: close\r\nContent-Length: "
                          + QByteArray::number(body.size()) + "\r\n\r\n" + body);
            socket->disconnectFromHost();
        });
    });
    const auto manifest = QStringLiteral(
        R"({"version":3,"items":[{"type":"PLUGIN","pluginId":"example.deep","name":{"":"Deep"},"regionsJson":[)"
        R"({"path":"walks","name":{"":"Walks"},"type":"gpx","items":[{"filename":"static.gpx","downloadurl":"http://example.test/static.gpx"}],)"
        R"("items-url":{"url":"http://127.0.0.1:%1/index.json","format":"json","items-path":"tracks",)"
        R"("mapping":{"filename":"@file","downloadurl":"@url","extra":{"a":{"b":{"c":{"d":{"e":{"f":{"g":{"h":"@file"}}}}}}}}}}}]}]})")
        .arg(server.serverPort()).toUtf8();
    const auto package = directory.filePath(QStringLiteral("feed.osf"));
    QVERIFY(writeBytes(package, MapDownloadFixtures::archiveBytes({{"items.json", manifest}})));
    QVERIFY(writePluginCatalog(directory));
    PluginFeedFixture fixture(directory);
    QVERIFY(fixture.plugins.importPackage(QUrl::fromLocalFile(package)));
    QVERIFY2(fixture.plugins.setStylePluginEnabled(QStringLiteral("example.deep"), true), qPrintable(fixture.plugins.error()));
    fixture.downloads.setCatalogType(int(MapCatalog::Type::Gpx));
    const auto item = [](const char *name) {
        const auto digest = QCryptographicHash::hash(QByteArray("plugin:example.deep/walks/") + name,
                                                     QCryptographicHash::Sha256).toHex().left(24);
        return QStringLiteral("plugin-%1-%2").arg(QString::fromLatin1(digest), QString::fromLatin1(name));
    };
    QTRY_VERIFY(!fixture.plugins.feedError().isEmpty());
    QVERIFY(!fixture.downloads.itemDetails(item("static.gpx")).isEmpty());
    QVERIFY(fixture.downloads.itemDetails(item("walk.gpx")).isEmpty());

    body = R"({"tracks":[]})";
    const auto before = requests;
    QSignalSpy retryFinished(&fixture.plugins, &PluginPackages::feedErrorChanged);
    fixture.plugins.retryDownloadFeeds();
    QTRY_VERIFY(requests > before);
    QTRY_VERIFY(!retryFinished.isEmpty());
    QVERIFY(!fixture.plugins.feedError().isEmpty());
    QVERIFY(!fixture.downloads.itemDetails(item("static.gpx")).isEmpty());
    QVERIFY(fixture.downloads.itemDetails(item("walk.gpx")).isEmpty());
}
