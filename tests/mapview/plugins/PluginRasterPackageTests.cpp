#include <OsmAndCore/QtExtensions.h>
#include <OsmAndCore/Map/OnlineRasterMapLayerProvider.h>

#include "mapview/plugins/PluginTest.h"
#include "mapview/plugins/PluginPackageTestSupport.h"
#include "mapview/TestSupport.h"
#include "fixtures/MapDownloadFixtures.h"
#include "map/MapSession.h"
#include "map/MapView.h"
#include "map/LocalRasterSource.h"
#include "map/OnlineRasterSources.h"
#include "plugins/PluginPackages.h"

#include <QBuffer>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QHostAddress>
#include <QImage>
#include <QLineF>
#include <QMap>
#include <QQmlApplicationEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QSettings>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QtTest>

#include <memory>

using namespace MapViewTestSupport;
using namespace PluginPackageTestSupport;

void PluginTest::managesPackagedSqliteRasterSources()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto database = directory.filePath(QStringLiteral("standalone.sqlitedb"));
    QImage tile(256, 256, QImage::Format_RGB32);
    tile.fill(Qt::cyan);
    QByteArray png;
    QBuffer imageBuffer(&png);
    QVERIFY(imageBuffer.open(QIODevice::WriteOnly));
    QVERIFY(tile.save(&imageBuffer, "PNG"));
    {
        auto db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), QStringLiteral("packaged-raster-test"));
        db.setDatabaseName(database);
        QVERIFY(db.open());
        QSqlQuery query(db);
        QVERIFY(query.exec(QStringLiteral("CREATE TABLE info(title, tilenumbering, minzoom, maxzoom, inverted_y, tilesize)")));
        QVERIFY(query.exec(QStringLiteral("INSERT INTO info VALUES('Offline tiles', 'simple', 1, 18, 1, 256)")));
        QVERIFY(query.exec(QStringLiteral("CREATE TABLE tiles(x, y, z, s, image, time, PRIMARY KEY(x,y,z,s))")));
        query.prepare(QStringLiteral("INSERT INTO tiles VALUES(?, ?, ?, 0, ?, 0)"));
        query.addBindValue(1);
        query.addBindValue(1);
        query.addBindValue(2);
        query.addBindValue(png);
        QVERIFY(query.exec());
    }
    QSqlDatabase::removeDatabase(QStringLiteral("packaged-raster-test"));
    QFile input(database);
    QVERIFY(input.open(QIODevice::ReadOnly));
    const auto bytes = input.readAll();
    const auto manifest = QByteArrayLiteral(
        R"({"version":3,"items":[{"type":"PLUGIN","pluginId":"example.sqlite","name":{"":"Tiles"}},)"
        R"({"type":"MAP_SOURCES","pluginId":"example.sqlite","items":[{"name":"Offline tiles","sql":true}]},)"
        R"({"type":"FILE","pluginId":"example.sqlite","subtype":"tiles_map","file":"tiles/Offline tiles.sqlitedb"}]})");
    const auto emptyDatabase = directory.filePath(QStringLiteral("empty.sqlitedb"));
    QVERIFY(QFile::copy(database, emptyDatabase));
    {
        auto db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), QStringLiteral("empty-package-raster"));
        db.setDatabaseName(emptyDatabase);
        QVERIFY(db.open());
        QSqlQuery query(db);
        QVERIFY(query.exec(QStringLiteral("DELETE FROM tiles")));
    }
    QSqlDatabase::removeDatabase(QStringLiteral("empty-package-raster"));
    QFile emptyInput(emptyDatabase);
    QVERIFY(emptyInput.open(QIODevice::ReadOnly));
    const auto emptyPackage = directory.filePath(QStringLiteral("empty.osf"));
    QVERIFY(writeBytes(emptyPackage, MapDownloadFixtures::archiveBytes({{"items.json", manifest},
        {"tiles/Offline tiles.sqlitedb", emptyInput.readAll()}})));
    const auto emptyStorage = directory.filePath(QStringLiteral("empty-package"));
    QSettings emptySettings(directory.filePath(QStringLiteral("empty-package.ini")), QSettings::IniFormat);
    QUrl emptyIdentity;
    {
        QQmlApplicationEngine engine;
        engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720}});
        engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
        QCOMPARE(engine.rootObjects().size(), 1);
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
        if (window && qEnvironmentVariableIsSet("OSMLIN_TEST_MAXIMIZE"))
            window->showMaximized();
        QVERIFY(window && QTest::qWaitForWindowActive(window));
        auto *map = window->findChild<MapView *>();
        QVERIFY(map);
        PluginPackages plugins(emptyStorage);
        plugins.restoreEnabledStyles(*map, emptySettings);
        MapSession session(*map, emptySettings);
        QVERIFY(plugins.importPackage(QUrl::fromLocalFile(emptyPackage)));
        QVERIFY2(plugins.setStylePluginEnabled(QStringLiteral("example.sqlite"), true), qPrintable(plugins.error()));
        QCOMPARE(map->pluginRasterSources().size(), 1);
        emptyIdentity = map->pluginRasterSources().first().toMap().value(QStringLiteral("url")).toUrl();
        const QPointF location(24.159547, 56.92607);
        map->restoreMaps({QUrl::fromLocalFile(QStringLiteral(OSMLIN_TEST_MAP))}, location, 12);
        QTRY_COMPARE(map->zoom(), 12);
        QTRY_VERIFY(map->mapAvailable());
        QTRY_VERIFY(QLineF(map->center(), location).length() < 0.00005);
        auto *configure = window->findChild<QObject *>(QStringLiteral("configureMapAction"));
        QVERIFY(configure && QMetaObject::invokeMethod(configure, "trigger"));
        waitForLayers(window);
        const auto item = [window](const char *name) {
            return sceneItem(window->contentItem(), QString::fromLatin1(name));
        };
        auto *touch = QTest::createTouchDevice();
        const auto tap = [window, touch](QQuickItem *control) {
            const auto center = sceneCenter(control);
            QTest::touchEvent(window, touch).press(0, center, window);
            QTest::touchEvent(window, touch).release(0, center, window);
        };
        QTRY_VERIFY(item("localRasterSource") && item("localRasterSource")->isVisible());
        tap(item("localRasterSource"));
        QTRY_VERIFY(item("downloadedRasterSource") && item("downloadedRasterSource")->isVisible());
        QTest::qWait(500);
        tap(item("downloadedRasterSource"));
        QTRY_COMPARE(map->localRasterSource(MapView::BaseRaster), emptyIdentity);
        QTRY_COMPARE(map->mapSource(), MapView::LocalRaster);
        auto *close = window->findChild<QObject *>(QStringLiteral("closeConfigureMap"));
        QVERIFY(close && QMetaObject::invokeMethod(close, "trigger"));
        waitForLayers(window);
        QTRY_VERIFY(map->mapAvailable());
        QTRY_VERIFY(QLineF(map->center(), location).length() < 0.00005);
        QCOMPARE(map->zoom(), 12);
        const auto corrupt = directory.filePath(QStringLiteral("corrupt-empty-test.sqlitedb"));
        QVERIFY(QFile::copy(database, corrupt));
        {
            auto db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), QStringLiteral("corrupt-empty-test"));
            db.setDatabaseName(corrupt);
            QVERIFY(db.open());
            QSqlQuery query(db);
            QVERIFY(query.exec(QStringLiteral("UPDATE tiles SET image=X'00'")));
        }
        QSqlDatabase::removeDatabase(QStringLiteral("corrupt-empty-test"));
        QVERIFY(!map->setLocalRasterSource(MapView::BaseRaster, QUrl::fromLocalFile(corrupt)));
        QCOMPARE(map->localRasterSource(MapView::BaseRaster), emptyIdentity);
        QCOMPARE(map->mapSource(), MapView::LocalRaster);
        QTest::qWait(100);
        QVERIFY(QLineF(map->center(), location).length() < 0.00005);
        QCOMPARE(map->zoom(), 12);
        saveScreenshot(window, QStringLiteral("phone-plugin-empty-sqlite.png"));
        emptySettings.sync();
    }
    {
        MapView map;
        PluginPackages plugins(emptyStorage);
        plugins.restoreEnabledStyles(map, emptySettings);
        MapSession session(map, emptySettings);
        QCOMPARE(map.localRasterSource(MapView::BaseRaster), emptyIdentity);
        QCOMPARE(map.mapSource(), MapView::LocalRaster);
    }
    const auto package = directory.filePath(QStringLiteral("tiles.osf"));
    QVERIFY(writeBytes(package, MapDownloadFixtures::archiveBytes({{"items.json", manifest},
        {"tiles/Offline tiles.sqlitedb", bytes}})));
    auto stringSqlManifest = manifest;
    stringSqlManifest.replace("\"sql\":true", "\"sql\":\"TrUe\"");
    const auto stringSqlPackage = directory.filePath(QStringLiteral("string-sql.osf"));
    QVERIFY(writeBytes(stringSqlPackage, MapDownloadFixtures::archiveBytes({{"items.json", stringSqlManifest},
        {"tiles/Offline tiles.sqlitedb", bytes}})));
    // Android stores BigPlanet zoom as 17 - logical zoom, with x and y unchanged.
    QTcpServer tileServer;
    QVERIFY(tileServer.listen(QHostAddress::LocalHost));
    const auto bigDatabase = directory.filePath(QStringLiteral("bigplanet.sqlitedb"));
    QVERIFY(QFile::copy(database, bigDatabase));
    {
        auto db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), QStringLiteral("bigplanet-raster-test"));
        db.setDatabaseName(bigDatabase);
        QVERIFY(db.open());
        QSqlQuery query(db);
        QVERIFY(query.exec(QStringLiteral("UPDATE info SET tilenumbering='BigPlanet', minzoom=-1, maxzoom=16")));
        QVERIFY(query.exec(QStringLiteral("ALTER TABLE info ADD COLUMN url")));
        QVERIFY(query.prepare(QStringLiteral("UPDATE info SET url=?")));
        query.addBindValue(QStringLiteral("http://127.0.0.1:%1/{z}/{x}/{y}").arg(tileServer.serverPort()));
        QVERIFY(query.exec());
        QVERIFY(query.exec(QStringLiteral("UPDATE tiles SET z=17-z")));
    }
    QSqlDatabase::removeDatabase(QStringLiteral("bigplanet-raster-test"));
    QFile bigInput(bigDatabase);
    QVERIFY(bigInput.open(QIODevice::ReadOnly));
    const auto bigPackage = directory.filePath(QStringLiteral("bigplanet.osf"));
    QVERIFY(writeBytes(bigPackage, MapDownloadFixtures::archiveBytes({{"items.json", manifest},
        {"tiles/Offline tiles.sqlitedb", bigInput.readAll()}})));
    for (const auto &candidate : {package, bigPackage, stringSqlPackage}) {
        MapView map;
        const auto suffix = QFileInfo(candidate).baseName();
        QSettings isolatedSettings(directory.filePath(suffix + QStringLiteral("-lookup.ini")), QSettings::IniFormat);
        PluginPackages plugins(directory.filePath(suffix + QStringLiteral("-lookup-packages")));
        plugins.restoreEnabledStyles(map, isolatedSettings);
        QVERIFY(plugins.importPackage(QUrl::fromLocalFile(candidate)));
        QVERIFY2(plugins.setStylePluginEnabled(QStringLiteral("example.sqlite"), true), qPrintable(plugins.error()));
        QCOMPARE(map.pluginRasterSources().size(), 1);
        const auto path = map.pluginRasterSources().first().toMap().value(QStringLiteral("path")).toString();
        const auto source = LocalRasterSource::open(path);
        QVERIFY(source);
        OsmAnd::IRasterMapLayerProvider::Request request;
        request.zoom = OsmAnd::ZoomLevel(2);
        request.tileId.x = 1;
        request.tileId.y = 1;
        std::shared_ptr<OsmAnd::IMapDataProvider::Data> data;
        QVERIFY(source->obtainData(request, data));
        QVERIFY(data);
        ++request.tileId.y;
        QVERIFY(source->obtainData(request, data));
        QVERIFY(!data);
        QTest::qWait(100);
        QVERIFY(!tileServer.hasPendingConnections());
    }
    // The historical package used x == y, which cannot detect swapped axes.
    // Keep its schema, image and manifest, but move its stored tile to (1, 2).
    const auto asymmetricDatabase = directory.filePath(QStringLiteral("asymmetric.sqlitedb"));
    QVERIFY(QFile::copy(database, asymmetricDatabase));
    {
        auto db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), QStringLiteral("asymmetric-package-raster"));
        db.setDatabaseName(asymmetricDatabase);
        QVERIFY(db.open());
        QSqlQuery query(db);
        QVERIFY(query.exec(QStringLiteral("UPDATE tiles SET y=2")));
    }
    QSqlDatabase::removeDatabase(QStringLiteral("asymmetric-package-raster"));
    QFile asymmetricInput(asymmetricDatabase);
    QVERIFY(asymmetricInput.open(QIODevice::ReadOnly));
    const auto asymmetricPackage = directory.filePath(QStringLiteral("asymmetric.osf"));
    QVERIFY(writeBytes(asymmetricPackage, MapDownloadFixtures::archiveBytes({{"items.json", manifest},
        {"tiles/Offline tiles.sqlitedb", asymmetricInput.readAll()}})));
    {
        MapView map;
        QSettings isolatedSettings(directory.filePath(QStringLiteral("asymmetric.ini")), QSettings::IniFormat);
        PluginPackages plugins(directory.filePath(QStringLiteral("asymmetric-packages")));
        plugins.restoreEnabledStyles(map, isolatedSettings);
        QVERIFY(plugins.importPackage(QUrl::fromLocalFile(asymmetricPackage)));
        QVERIFY2(plugins.setStylePluginEnabled(QStringLiteral("example.sqlite"), true), qPrintable(plugins.error()));
        QCOMPARE(map.pluginRasterSources().size(), 1);
        const auto path = map.pluginRasterSources().first().toMap().value(QStringLiteral("path")).toString();
        const auto source = LocalRasterSource::open(path);
        QVERIFY(source);
        OsmAnd::IRasterMapLayerProvider::Request request;
        request.zoom = OsmAnd::ZoomLevel(2);
        request.tileId.x = 1;
        request.tileId.y = 2;
        std::shared_ptr<OsmAnd::IMapDataProvider::Data> data;
        QVERIFY(source->obtainData(request, data));
        QVERIFY(data);
        request.tileId.x = 2;
        request.tileId.y = 1;
        QVERIFY(source->obtainData(request, data));
        QVERIFY(!data);
    }
    tile.fill(Qt::magenta);
    QByteArray updatedPng;
    QBuffer updatedBuffer(&updatedPng);
    QVERIFY(updatedBuffer.open(QIODevice::WriteOnly));
    QVERIFY(tile.save(&updatedBuffer, "PNG"));
    const auto updatedDatabase = directory.filePath(QStringLiteral("updated.sqlitedb"));
    QVERIFY(QFile::copy(database, updatedDatabase));
    {
        auto db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), QStringLiteral("updated-raster-test"));
        db.setDatabaseName(updatedDatabase);
        QVERIFY(db.open());
        QSqlQuery query(db);
        QVERIFY(query.prepare(QStringLiteral("UPDATE tiles SET image=?")));
        query.addBindValue(updatedPng);
        QVERIFY(query.exec());
    }
    QSqlDatabase::removeDatabase(QStringLiteral("updated-raster-test"));
    QFile updatedInput(updatedDatabase);
    QVERIFY(updatedInput.open(QIODevice::ReadOnly));
    const auto updatedPackage = directory.filePath(QStringLiteral("updated.osf"));
    QVERIFY(writeBytes(updatedPackage, MapDownloadFixtures::archiveBytes({{"items.json", manifest},
        {"tiles/Offline tiles.sqlitedb", updatedInput.readAll()}})));
    const auto badPackage = directory.filePath(QStringLiteral("bad.osf"));
    QVERIFY(writeBytes(badPackage, MapDownloadFixtures::archiveBytes({{"items.json", manifest},
        {"tiles/Offline tiles.sqlitedb", QByteArrayLiteral("not sqlite")}})));
    const auto badStringSqlPackage = directory.filePath(QStringLiteral("bad-string-sql.osf"));
    QVERIFY(writeBytes(badStringSqlPackage, MapDownloadFixtures::archiveBytes({{"items.json", stringSqlManifest},
        {"tiles/Offline tiles.sqlitedb", QByteArrayLiteral("not sqlite")}})));
    const auto missingPackage = directory.filePath(QStringLiteral("missing.osf"));
    QVERIFY(writeBytes(missingPackage, MapDownloadFixtures::archiveBytes({{"items.json", manifest}})));
    const auto multiManifest = QByteArrayLiteral(
        R"({"version":3,"items":[{"type":"PLUGIN","pluginId":"example.sqlite","name":{"":"Tiles"}},)"
        R"({"type":"MAP_SOURCES","pluginId":"example.sqlite","items":[{"name":"Offline tiles","sql":true},{"name":"Second","sql":true}]},)"
        R"({"type":"FILE","pluginId":"example.sqlite","subtype":"tiles_map","file":"tiles/Offline tiles.sqlitedb"},)"
        R"({"type":"FILE","pluginId":"example.sqlite","subtype":"tiles_map","file":"tiles/Second.sqlitedb"}]})");
    const auto badMultiPackage = directory.filePath(QStringLiteral("bad-multi.osf"));
    QVERIFY(writeBytes(badMultiPackage, MapDownloadFixtures::archiveBytes({{"items.json", multiManifest},
        {"tiles/Offline tiles.sqlitedb", bytes}, {"tiles/Second.sqlitedb", QByteArrayLiteral("invalid database")}})));
    const auto styleManifest = QByteArrayLiteral(
        R"({"version":3,"items":[{"type":"PLUGIN","pluginId":"example.sqlite","name":{"":"Tiles"}},)"
        R"({"type":"MAP_SOURCES","pluginId":"example.sqlite","items":[{"name":"Offline tiles","sql":true}]},)"
        R"({"type":"FILE","pluginId":"example.sqlite","subtype":"tiles_map","file":"tiles/Offline tiles.sqlitedb"},)"
        R"({"type":"FILE","pluginId":"example.sqlite","subtype":"rendering_style","file":"rendering/broken.render.xml"}]})");
    const auto badStylePackage = directory.filePath(QStringLiteral("bad-style.osf"));
    QVERIFY(writeBytes(badStylePackage, MapDownloadFixtures::archiveBytes({{"items.json", styleManifest},
        {"tiles/Offline tiles.sqlitedb", bytes}, {"rendering/broken.render.xml", QByteArrayLiteral("not xml")}})));
    const auto noTileManifest = QByteArrayLiteral(
        R"({"version":3,"items":[{"type":"PLUGIN","pluginId":"example.sqlite","name":{"":"Tiles"}},)"
        R"({"type":"FILE","pluginId":"example.sqlite","subtype":"rendering_style","file":"rendering/valley.render.xml"}]})");
    const auto noTilePackage = directory.filePath(QStringLiteral("no-tiles.osf"));
    QVERIFY(writeBytes(noTilePackage, MapDownloadFixtures::archiveBytes({{"items.json", noTileManifest},
        {"rendering/valley.render.xml", valleyStyle}})));
    const auto storage = directory.filePath(QStringLiteral("packages"));
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    QString key;
    QUrl identity;
    {
        MapView map;
        QSettings badSettings(directory.filePath(QStringLiteral("bad-settings.ini")), QSettings::IniFormat);
        PluginPackages plugins(directory.filePath(QStringLiteral("bad-packages")));
        plugins.restoreEnabledStyles(map, badSettings);
        QVERIFY(plugins.importPackage(QUrl::fromLocalFile(badPackage)));
        QVERIFY(!plugins.setStylePluginEnabled(QStringLiteral("example.sqlite"), true));
        QVERIFY(map.pluginRasterSources().isEmpty());
    }
    for (const auto &invalidPackage : {badMultiPackage, badStylePackage}) {
        MapView map;
        const auto caseDir = directory.filePath(QFileInfo(invalidPackage).baseName());
        QSettings isolatedSettings(caseDir + QStringLiteral(".ini"), QSettings::IniFormat);
        PluginPackages plugins(caseDir);
        plugins.restoreEnabledStyles(map, isolatedSettings);
        QVERIFY(plugins.importPackage(QUrl::fromLocalFile(invalidPackage)));
        const auto sentinel = QDir(caseDir).filePath(QStringLiteral("user-owned.sqlitedb"));
        QVERIFY(writeBytes(sentinel, bytes));
        QVERIFY(!plugins.setStylePluginEnabled(QStringLiteral("example.sqlite"), true));
        QVERIFY(map.pluginRasterSources().isEmpty());
        QFile retained(sentinel);
        QVERIFY(retained.open(QIODevice::ReadOnly));
        QCOMPARE(retained.readAll(), bytes);
        QVERIFY(QDir(caseDir).entryList({QStringLiteral(".raster-*.sqlitedb")},
            QDir::Files | QDir::Hidden).isEmpty());
    }
    {
        QQmlApplicationEngine engine;
        engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720}});
        engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
        QCOMPARE(engine.rootObjects().size(), 1);
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
        if (window && qEnvironmentVariableIsSet("OSMLIN_TEST_MAXIMIZE"))
            window->showMaximized();
        QVERIFY(window && QTest::qWaitForWindowActive(window));
        auto *map = window->findChild<MapView *>();
        QVERIFY(map);
        QSettings renderSettings(directory.filePath(QStringLiteral("render-settings.ini")), QSettings::IniFormat);
        PluginPackages plugins(directory.filePath(QStringLiteral("render-packages")));
        plugins.restoreEnabledStyles(*map, renderSettings);
        QVERIFY(plugins.importPackage(QUrl::fromLocalFile(package)));
        QVERIFY2(plugins.setStylePluginEnabled(QStringLiteral("example.sqlite"), true), qPrintable(plugins.error()));
        QCOMPARE(map->pluginRasterSources().size(), 1);
        const auto url = map->pluginRasterSources().first().toMap().value(QStringLiteral("url")).toUrl();
        auto *configure = window->findChild<QObject *>(QStringLiteral("configureMapAction"));
        QVERIFY(configure && QMetaObject::invokeMethod(configure, "trigger"));
        waitForLayers(window);
        const auto item = [window](const char *name) {
            return sceneItem(window->contentItem(), QString::fromLatin1(name));
        };
        auto *touch = QTest::createTouchDevice();
        const auto tap = [window, touch](QQuickItem *control) {
            const auto center = sceneCenter(control);
            QTest::touchEvent(window, touch).press(0, center, window);
            QTest::touchEvent(window, touch).release(0, center, window);
        };
        QTRY_VERIFY(item("localRasterSource") && item("localRasterSource")->isVisible());
        tap(item("localRasterSource"));
        QTRY_VERIFY(item("downloadedRasterSource") && item("downloadedRasterSource")->isVisible());
        // Let the modal dialog finish its opening transition before deriving the touch point.
        QTest::qWait(500);
        tap(item("downloadedRasterSource"));
        QTRY_COMPARE(map->localRasterSource(MapView::BaseRaster), url);
        QTRY_COMPARE(map->mapSource(), MapView::LocalRaster);
        auto *close = window->findChild<QObject *>(QStringLiteral("closeConfigureMap"));
        QVERIFY(close && QMetaObject::invokeMethod(close, "trigger"));
        waitForLayers(window);
        QTRY_VERIFY(map->mapAvailable() && showsTrack(mapImage(window), qRgb(0, 255, 255)));
        saveScreenshot(window, QStringLiteral("phone-plugin-sqlite-raster.png"));
        QVERIFY(map->setLocalRasterSource(MapView::OverlayRaster, url));
        const auto key = plugins.packages().first().toMap().value(QStringLiteral("key")).toString();
        const auto activePath = map->pluginRasterSources().first().toMap().value(QStringLiteral("path")).toString();
        QVERIFY(QFile::exists(activePath));
        QVERIFY(!plugins.updatePackage(key, QUrl::fromLocalFile(badPackage)));
        QCOMPARE(map->localRasterSource(MapView::BaseRaster), url);
        QVERIFY(QFile::exists(activePath));
        QTRY_VERIFY(showsTrack(mapImage(window), qRgb(0, 255, 255)));
        QVERIFY(plugins.setStylePluginEnabled(QStringLiteral("example.sqlite"), false));
        QVERIFY(!QFile::exists(activePath));
        QVERIFY(!plugins.updatePackage(key, QUrl::fromLocalFile(badPackage)));
        QVERIFY(!plugins.updatePackage(key, QUrl::fromLocalFile(badStringSqlPackage)));
        QVERIFY(!plugins.updatePackage(key, QUrl::fromLocalFile(missingPackage)));
        QVERIFY(!plugins.updatePackage(key, QUrl::fromLocalFile(badMultiPackage)));
        QVERIFY(!plugins.updatePackage(key, QUrl::fromLocalFile(badStylePackage)));
        QVERIFY2(plugins.setStylePluginEnabled(QStringLiteral("example.sqlite"), true), qPrintable(plugins.error()));
        QVERIFY(map->setLocalRasterSource(MapView::BaseRaster, url));
        map->setMapSource(MapView::LocalRaster);
        QTRY_VERIFY(showsTrack(mapImage(window), qRgb(0, 255, 255)));
        QVERIFY(plugins.setStylePluginEnabled(QStringLiteral("example.sqlite"), false));
        QVERIFY2(plugins.updatePackage(key, QUrl::fromLocalFile(updatedPackage)), qPrintable(plugins.error()));
        QVERIFY2(plugins.setStylePluginEnabled(QStringLiteral("example.sqlite"), true), qPrintable(plugins.error()));
        QCOMPARE(map->pluginRasterSources().first().toMap().value(QStringLiteral("url")).toUrl(), url);
        QCOMPARE(map->localRasterSource(MapView::BaseRaster), url);
        QCOMPARE(map->localRasterSource(MapView::OverlayRaster), url);
        QCOMPARE(map->mapSource(), MapView::LocalRaster);
        QTRY_VERIFY(map->mapAvailable() && showsTrack(mapImage(window), qRgb(255, 0, 255)));
        saveScreenshot(window, QStringLiteral("phone-plugin-sqlite-updated.png"));
    }
    {
        MapView map;
        PluginPackages plugins(storage);
        plugins.restoreEnabledStyles(map, settings);
        MapSession session(map, settings, nullptr);
        QVERIFY(plugins.importPackage(QUrl::fromLocalFile(package)));
        key = plugins.packages().first().toMap().value(QStringLiteral("key")).toString();
        QVERIFY2(plugins.setStylePluginEnabled(QStringLiteral("example.sqlite"), true), qPrintable(plugins.error()));
        QCOMPARE(map.pluginRasterSources().size(), 1);
        identity = map.pluginRasterSources().first().toMap().value(QStringLiteral("url")).toUrl();
        QVERIFY(map.setLocalRasterSource(MapView::BaseRaster, identity));
        QVERIFY(map.setLocalRasterSource(MapView::OverlayRaster, identity));
        QVERIFY(map.setLocalRasterSource(MapView::UnderlayRaster, QUrl::fromLocalFile(database)));
        QVERIFY(!plugins.updatePackage(key, QUrl::fromLocalFile(package)));
        QVERIFY(!plugins.removePackage(key));
        settings.sync();
    }
    {
        MapView map;
        PluginPackages plugins(storage);
        plugins.restoreEnabledStyles(map, settings);
        MapSession session(map, settings, nullptr);
        QCOMPARE(map.localRasterSource(MapView::BaseRaster), identity);
        QCOMPARE(map.localRasterSource(MapView::OverlayRaster), identity);
        QCOMPARE(map.localRasterSource(MapView::UnderlayRaster), QUrl::fromLocalFile(database));
        QVERIFY(plugins.setStylePluginEnabled(QStringLiteral("example.sqlite"), false));
        QVERIFY(map.localRasterSource(MapView::BaseRaster).isEmpty());
        QVERIFY(map.localRasterSource(MapView::OverlayRaster).isEmpty());
        QCOMPARE(map.suspendedPluginRasterSource(MapView::BaseRaster), identity);
        QCOMPARE(map.suspendedPluginRasterSource(MapView::OverlayRaster), identity);
        QVERIFY(map.pluginRasterSources().isEmpty());
        QCOMPARE(map.localRasterSource(MapView::UnderlayRaster), QUrl::fromLocalFile(database));
        QVERIFY(QFile::exists(database));
        QVERIFY(!plugins.updatePackage(key, QUrl::fromLocalFile(badPackage)));
        QVERIFY(!plugins.updatePackage(key, QUrl::fromLocalFile(missingPackage)));
        QVERIFY2(plugins.setStylePluginEnabled(QStringLiteral("example.sqlite"), true), qPrintable(plugins.error()));
        QCOMPARE(map.pluginRasterSources().first().toMap().value(QStringLiteral("url")).toUrl(), identity);
        QVERIFY(plugins.setStylePluginEnabled(QStringLiteral("example.sqlite"), false));
        QVERIFY2(plugins.updatePackage(key, QUrl::fromLocalFile(package)), qPrintable(plugins.error()));
        QVERIFY2(plugins.setStylePluginEnabled(QStringLiteral("example.sqlite"), true), qPrintable(plugins.error()));
        QVERIFY(plugins.setStylePluginEnabled(QStringLiteral("example.sqlite"), false));
        QVERIFY(plugins.removePackage(key));
        QVERIFY(QFile::exists(database));
    }
    {
        MapView map;
        PluginPackages plugins(storage);
        plugins.restoreEnabledStyles(map, settings);
        MapSession session(map, settings, nullptr);
        QCOMPARE(map.suspendedPluginRasterSource(MapView::BaseRaster), identity);
        QVERIFY(map.setLocalRasterSource(MapView::BaseRaster, QUrl::fromLocalFile(database)));
        QVERIFY(map.suspendedPluginRasterSource(MapView::BaseRaster).isEmpty());
        QVERIFY(QFile::exists(database));
    }
    {
        const auto caseDir = directory.filePath(QStringLiteral("restart-case"));
        QSettings prefs(directory.filePath(QStringLiteral("restart.ini")), QSettings::IniFormat);
        QString restartKey;
        {
            MapView map;
            map.setMapStyleDirectory(directory.filePath(QStringLiteral("restart-styles")));
            PluginPackages plugins(caseDir);
            plugins.restoreEnabledStyles(map, prefs);
            MapSession session(map, prefs);
            QVERIFY(plugins.importPackage(QUrl::fromLocalFile(package)));
            restartKey = plugins.packages().first().toMap().value(QStringLiteral("key")).toString();
            QVERIFY2(plugins.setStylePluginEnabled(QStringLiteral("example.sqlite"), true), qPrintable(plugins.error()));
            QVERIFY(map.setLocalRasterSource(MapView::BaseRaster, identity));
            QVERIFY(map.setLocalRasterSource(MapView::OverlayRaster, identity));
            map.setMapSource(MapView::LocalRaster);
            QVERIFY(plugins.setStylePluginEnabled(QStringLiteral("example.sqlite"), false));
            QCOMPARE(map.suspendedPluginRasterSource(MapView::BaseRaster), identity);
            map.setMapSource(static_cast<MapView::MapSource>(-1));
            QCOMPARE(map.suspendedPluginRasterSource(MapView::BaseRaster), identity);
            map.setMapSource(MapView::OnlineRaster);
            QCOMPARE(map.suspendedPluginRasterSource(MapView::BaseRaster), identity);
            QVERIFY(map.suspendedPluginBaseActive());
            QVERIFY(plugins.updatePackage(restartKey, QUrl::fromLocalFile(updatedPackage)));
            prefs.sync();
        }
        {
            MapView map;
            map.setMapStyleDirectory(directory.filePath(QStringLiteral("restart-styles")));
            PluginPackages plugins(caseDir);
            plugins.restoreEnabledStyles(map, prefs);
            MapSession session(map, prefs);
            QVERIFY2(plugins.setStylePluginEnabled(QStringLiteral("example.sqlite"), true), qPrintable(plugins.error()));
            QCOMPARE(map.localRasterSource(MapView::BaseRaster), identity);
            QCOMPARE(map.localRasterSource(MapView::OverlayRaster), identity);
            QCOMPARE(map.mapSource(), MapView::LocalRaster);
            QVERIFY(plugins.setStylePluginEnabled(QStringLiteral("example.sqlite"), false));
            QVERIFY(map.setLocalRasterSource(MapView::BaseRaster, QUrl::fromLocalFile(database)));
            QVERIFY2(plugins.setStylePluginEnabled(QStringLiteral("example.sqlite"), true), qPrintable(plugins.error()));
            QCOMPARE(map.localRasterSource(MapView::BaseRaster), QUrl::fromLocalFile(database));
            QCOMPARE(map.localRasterSource(MapView::OverlayRaster), identity);
            QVERIFY(plugins.setStylePluginEnabled(QStringLiteral("example.sqlite"), false));
            QVERIFY2(plugins.updatePackage(restartKey, QUrl::fromLocalFile(noTilePackage)), qPrintable(plugins.error()));
            QVERIFY2(plugins.setStylePluginEnabled(QStringLiteral("example.sqlite"), true), qPrintable(plugins.error()));
            QVERIFY(map.pluginRasterSources().isEmpty());
            QVERIFY(map.localRasterSource(MapView::OverlayRaster).isEmpty());
            QVERIFY(map.suspendedPluginRasterSource(MapView::OverlayRaster).isEmpty());
            QCOMPARE(map.localRasterSource(MapView::BaseRaster), QUrl::fromLocalFile(database));
            QVERIFY(QFile::exists(database));
        }
    }
}

void PluginTest::convertsPluginRasterExpiryValues()
{
    QTemporaryDir expiryDirectory;
    QVERIFY(expiryDirectory.isValid());
    const auto expirySourcesFile = expiryDirectory.filePath(QStringLiteral("sources.xml"));
    const auto expiryCache = expiryDirectory.filePath(QStringLiteral("cache"));
    const auto expiryPackagesDirectory = expiryDirectory.filePath(QStringLiteral("packages"));
    const auto plugin = QStringLiteral("example.layers");
    QVERIFY(writeBytes(expirySourcesFile, QByteArrayLiteral("<tile_sources/>")));
    OnlineRasterSources expirySources(expirySourcesFile, expiryCache);
    const auto definitions = QByteArrayLiteral(
        R"({"items":[{"name":"Bad expiry","url":"https://example.net/{0}/{1}/{2}.png","timesupported":true,"expire":"invalid"},)"
        R"({"name":"Minutes","url":"https://example.net/{0}/{1}/{2}.png","timesupported":true,"expire":"2.9"},)"
        R"({"name":"Exponent","url":"https://example.net/{0}/{1}/{2}.png","timesupported":true,"expire":"3.600001e6"},)"
        R"({"name":"Huge","url":"https://example.net/{0}/{1}/{2}.png","timesupported":true,"expire":"1e30"},)"
        R"({"name":"Fraction","url":"https://example.net/{0}/{1}/{2}.png","timesupported":true,"expire":2.9},)"
        R"({"name":"Negative","url":"https://example.net/{0}/{1}/{2}.png","timesupported":true,"expire":-2},)"
        R"({"name":"Zero","url":"https://example.net/{0}/{1}/{2}.png","timesupported":true,"expire":0},)"
        R"({"name":"Disabled","url":"https://example.net/{0}/{1}/{2}.png","timesupported":false,"expire":2}]})");
    const auto expiryPackage = expiryDirectory.filePath(QStringLiteral("expiry.osf"));
    const auto expiryManifest = QByteArrayLiteral(
        R"({"version":3,"items":[{"type":"PLUGIN","pluginId":"example.layers","name":{"":"Expiry"}},)"
        R"({"type":"MAP_SOURCES","pluginId":"example.layers","file":"expiry.json"}]})");
    QVERIFY(writeBytes(expiryPackage, MapDownloadFixtures::archiveBytes(
        {{"items.json", expiryManifest}, {"expiry.json", definitions}})));
    QSettings expirySettings(expiryDirectory.filePath(QStringLiteral("expiry-settings.ini")), QSettings::IniFormat);
    MapView expiryMap;
    PluginPackages expiryPackages(expiryPackagesDirectory);
    expiryPackages.restoreEnabledStyles(expiryMap, expirySettings, &expirySources);
    QVERIFY2(expiryPackages.importPackage(QUrl::fromLocalFile(expiryPackage)), qPrintable(expiryPackages.error()));
    QVERIFY2(expiryPackages.setStylePluginEnabled(plugin, true), qPrintable(expiryPackages.error()));
    QVERIFY(expirySources.provider(QStringLiteral("plugin:example.layers/Bad%20expiry")));
    QCOMPARE(expirySources.provider(QStringLiteral("plugin:example.layers/Bad%20expiry"))->_tileSource->expirationTimeMillis, -1L);
    QVERIFY(expirySources.provider(QStringLiteral("plugin:example.layers/Minutes")));
    QCOMPARE(expirySources.provider(QStringLiteral("plugin:example.layers/Minutes"))->_tileSource->expirationTimeMillis, 120000L);
    QVERIFY(expirySources.provider(QStringLiteral("plugin:example.layers/Exponent")));
    QCOMPARE(expirySources.provider(QStringLiteral("plugin:example.layers/Exponent"))->_tileSource->expirationTimeMillis, 3600001L);
    QVERIFY(expirySources.provider(QStringLiteral("plugin:example.layers/Huge")));
    QCOMPARE(expirySources.provider(QStringLiteral("plugin:example.layers/Huge"))->_tileSource->expirationTimeMillis, std::numeric_limits<long>::max());
    QVERIFY(expirySources.provider(QStringLiteral("plugin:example.layers/Fraction")));
    QCOMPARE(expirySources.provider(QStringLiteral("plugin:example.layers/Fraction"))->_tileSource->expirationTimeMillis, 120000L);
    // Identical URL and expiry must not collapse distinct source IDs into one cache.
    const auto minutes = expirySources.provider(QStringLiteral("plugin:example.layers/Minutes"));
    const auto fraction = expirySources.provider(QStringLiteral("plugin:example.layers/Fraction"));
    QVERIFY(minutes && fraction);
    QCOMPARE(minutes->_tileSource->urlToLoad, fraction->_tileSource->urlToLoad);
    QCOMPARE(QFileInfo(minutes->localCachePath).absolutePath(), QDir(expiryCache).absolutePath());
    QCOMPARE(QFileInfo(fraction->localCachePath).absolutePath(), QDir(expiryCache).absolutePath());
    QVERIFY(QDir(minutes->localCachePath).absolutePath() != QDir(fraction->localCachePath).absolutePath());
    QVERIFY(expirySources.provider(QStringLiteral("plugin:example.layers/Negative")));
    QCOMPARE(expirySources.provider(QStringLiteral("plugin:example.layers/Negative"))->_tileSource->expirationTimeMillis, -2L);
    QVERIFY(expirySources.provider(QStringLiteral("plugin:example.layers/Zero")));
    QCOMPARE(expirySources.provider(QStringLiteral("plugin:example.layers/Zero"))->_tileSource->expirationTimeMillis, 0L);
    QVERIFY(expirySources.provider(QStringLiteral("plugin:example.layers/Disabled")));
    QCOMPARE(expirySources.provider(QStringLiteral("plugin:example.layers/Disabled"))->_tileSource->expirationTimeMillis, -1L);
}

void PluginTest::activatesAndroidPluginRasterSources()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QTcpServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    QImage tile(256, 256, QImage::Format_RGB32);
    tile.fill(Qt::cyan);
    QByteArray png;
    QBuffer imageBuffer(&png);
    QVERIFY(imageBuffer.open(QIODevice::WriteOnly) && tile.save(&imageBuffer, "PNG"));
    QList<QByteArray> requests;
    connect(&server, &QTcpServer::newConnection, &server, [&] {
        while (server.hasPendingConnections()) {
            auto *socket = server.nextPendingConnection();
            connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
            connect(socket, &QTcpSocket::readyRead, socket, [&, socket, header = QByteArray()]() mutable {
                header += socket->readAll();
                if (!header.contains("\r\n\r\n"))
                    return;
                requests.append(header);
                socket->write("HTTP/1.1 200 OK\r\nContent-Type: image/png\r\nConnection: close\r\nContent-Length: "
                              + QByteArray::number(png.size()) + "\r\n\r\n" + png);
                socket->disconnectFromHost();
            });
        }
    });
    const auto storage = directory.filePath(QStringLiteral("packages"));
    const auto styles = directory.filePath(QStringLiteral("styles"));
    const auto sourcesFile = directory.filePath(QStringLiteral("sources.xml"));
    const auto cache = directory.filePath(QStringLiteral("cache"));
    const auto package = directory.filePath(QStringLiteral("raster.osf"));
    QVERIFY(writeBytes(sourcesFile, QByteArrayLiteral(
        R"(<tile_sources><tile_source name="Valley" url_template="https://example.org/{z}/{x}/{y}.png"/></tile_sources>)")));
    const auto manifest = QByteArrayLiteral(
        R"({"version":3,"items":[)"
        R"({"type":"PLUGIN","pluginId":"example.layers","name":{"":"Valley layers"}},)"
        R"({"type":"FILE","pluginId":"example.layers","subtype":"rendering_style","file":"rendering/valley.render.xml"},)"
        R"({"type":"MAP_SOURCES","pluginId":"example.layers","file":"map_sources.json"},)"
        R"({"type":"MAP_SOURCES","pluginId":"example.layers","file":"missing-sources.json"},)"
        R"({"type":"MAP_SOURCES","pluginId":"example.layers","items":[)"
        R"({"name":"Contours","url":"https://example.net/{0}/{1}/{2}.png","minZoom":2,"maxZoom":16}]}]})");
    const auto raster = QByteArray(
        R"({"items":[{"name":"Unsupported database","sql":true},)"
        R"({"name":"Online database","sql":true,"url":"http://127.0.0.1:PORT/{0}/{1}/{2}.png","minZoom":2,"maxZoom":17,"inversiveZoom":true},)"
        R"({"name":"Valley","url":"https://example.net/{0}/{1}/{2}.png","minZoom":3,"maxZoom":17,"tileSize":256,"timesupported":"TRUE","ellipsoid":"TrUe","inverted_y":"TRUE","expire":"3600001"},)"
        R"({"name":"Invalid","url":"file:///bad"}]})").replace("PORT", QByteArray::number(server.serverPort()));
    QVERIFY(writeBytes(package, MapDownloadFixtures::archiveBytes({{"items.json", manifest},
        {"map_sources.json", raster}, {"rendering/valley.render.xml", valleyStyle}})));
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    const auto plugin = QStringLiteral("example.layers");
    const auto valley = QStringLiteral("Valley");
    const auto pluginValley = QStringLiteral("plugin:example.layers/Valley");
    const auto pluginContours = QStringLiteral("plugin:example.layers/Contours");
    const auto pluginDatabase = QStringLiteral("plugin:example.layers/Online%20database");
    {
        MapView map;
        map.setMapStyleDirectory(styles);
        OnlineRasterSources sources(sourcesFile, cache);
        PluginPackages packages(storage);
        packages.restoreEnabledStyles(map, settings, &sources);
        QVERIFY(sources.provider(valley));
        QVERIFY2(packages.importPackage(QUrl::fromLocalFile(package)), qPrintable(packages.error()));
        QVERIFY(!packages.importPackage(QUrl::fromLocalFile(package)));
        QCOMPARE(sources.rowCount(), 1);
        QVERIFY(!sources.provider(pluginValley));
        QVERIFY2(packages.setStylePluginEnabled(plugin, true), qPrintable(packages.error()));
        QCOMPARE(sources.rowCount(), 4);
        QVERIFY(sources.provider(pluginValley));
        QCOMPARE(sources.provider(pluginValley)->_tileSource->expirationTimeMillis, 3600001L);
        QVERIFY(sources.provider(pluginValley)->_tileSource->ellipticYTile);
        QVERIFY(sources.provider(pluginValley)->_tileSource->invertedYTile);
        QVERIFY(sources.provider(pluginContours));
        QVERIFY(sources.provider(pluginDatabase));
        QVERIFY(sources.provider(pluginValley) != sources.provider(valley));
        QVERIFY(map.setMapAppearance(QStringLiteral("valley"), 100, 100));
    }

    OnlineRasterSources sources(sourcesFile, cache, QUrl::fromLocalFile(sourcesFile));
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                 {QStringLiteral("onlineRasterSources"), QVariant::fromValue(&sources)}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window && QTest::qWaitForWindowActive(window));
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    map->setMapStyleDirectory(styles);
    PluginPackages restored(storage);
    restored.restoreEnabledStyles(*map, settings, &sources);
    QVERIFY2(restored.error().isEmpty(), qPrintable(restored.error()));
    QCOMPARE(sources.rowCount(), 4);
    QCOMPARE(sources.provider(pluginValley)->_tileSource->expirationTimeMillis, 3600001L);
    QVERIFY(sources.provider(pluginValley)->_tileSource->ellipticYTile);
    QVERIFY(sources.provider(pluginValley)->_tileSource->invertedYTile);
    auto *configure = window->findChild<QObject *>(QStringLiteral("configureMapAction"));
    QVERIFY(configure && QMetaObject::invokeMethod(configure, "trigger"));
    waitForLayers(window);
    auto *touch = QTest::createTouchDevice();
    const auto item = [window](const QString &name) {
        return sceneItem(window->contentItem(), name);
    };
    const auto tap = [window, touch](QQuickItem *control, int id) {
        const auto center = sceneCenter(control);
        QTest::touchEvent(window, touch).press(id, center, window);
        QTest::touchEvent(window, touch).release(id, center, window);
    };
    const auto baseRow = QStringLiteral("onlineRasterSource");
    const auto pluginRow = QStringLiteral("onlineRasterSource-") + pluginDatabase;
    QTRY_VERIFY(item(baseRow) && item(baseRow)->isVisible());
    tap(item(baseRow), 0);
    QTRY_VERIFY(item(pluginRow) && item(pluginRow)->isVisible());
    saveScreenshot(window, QStringLiteral("phone-plugin-raster-sources.png"));
    tap(item(pluginRow), 1);
    QTRY_COMPARE(map->mapSource(), MapView::OnlineRaster);
    QCOMPARE(map->onlineRasterSource(MapView::BaseRaster), pluginDatabase);
    QCOMPARE(map->onlineBaseTitle(), QStringLiteral("Online database"));
    QTRY_VERIFY(!requests.isEmpty());
    QVERIFY(sources.provider(pluginDatabase));
    const auto cachePath = sources.provider(pluginDatabase)->localCachePath;
    QVERIFY(QDir(cachePath).absolutePath() != QDir(cache).absolutePath());
    QCOMPARE(QFileInfo(cachePath).absolutePath(), QDir(cache).absolutePath());
    const auto snapshotTiles = [&cachePath] {
        QMap<QString, QByteArray> result;
        QDirIterator it(cachePath, QStringList{QStringLiteral("*.tile")},
                        QDir::Files, QDirIterator::Subdirectories);
        while (it.hasNext()) {
            const auto path = it.next();
            QFile file(path);
            if (!file.open(QIODevice::ReadOnly))
                return QMap<QString, QByteArray>{};
            const auto bytes = file.readAll();
            if (file.error() != QFileDevice::NoError || bytes.isEmpty())
                return QMap<QString, QByteArray>{};
            result.insert(QDir(cachePath).relativeFilePath(path), bytes);
        }
        return result;
    };
    QTRY_VERIFY(!snapshotTiles().isEmpty());
    auto beforeDisable = snapshotTiles();
    QTest::qWait(200);
    QTRY_VERIFY(([&] {
        const auto current = snapshotTiles();
        const bool stable = !current.isEmpty() && current == beforeDisable;
        beforeDisable = current;
        return stable;
    })());
    QVERIFY(!beforeDisable.isEmpty());
    const auto sentinel = QDir(cache).filePath(QStringLiteral("personal-sentinel/keep"));
    QVERIFY(QDir().mkpath(QFileInfo(sentinel).absolutePath()));
    QVERIFY(writeBytes(sentinel, QByteArrayLiteral("personal cache")));
    QVERIFY(map->setOnlineRasterSource(MapView::OverlayRaster, &sources, pluginContours));
    QVERIFY(map->setOnlineRasterSource(MapView::OverlayRaster, &sources, pluginDatabase));
    QCOMPARE(map->onlineRasterSource(MapView::OverlayRaster), pluginDatabase);
    QVERIFY(map->setOnlineRasterSource(MapView::UnderlayRaster, &sources, valley));
    QVERIFY(restored.setStylePluginEnabled(plugin, false));
    QCOMPARE(map->mapSource(), MapView::OfflineVector);
    QVERIFY(map->onlineRasterSource(MapView::BaseRaster).isEmpty());
    QVERIFY(map->onlineRasterSource(MapView::OverlayRaster).isEmpty());
    QCOMPARE(map->onlineRasterSource(MapView::UnderlayRaster), valley);
    QCOMPARE(sources.rowCount(), 1);
    QVERIFY(!sources.provider(pluginValley));
    QVERIFY(!sources.provider(pluginDatabase));
    const auto afterDisable = snapshotTiles();
    for (auto it = beforeDisable.cbegin(); it != beforeDisable.cend(); ++it) {
        QVERIFY2(afterDisable.contains(it.key()), qPrintable(it.key()));
        QCOMPARE(afterDisable.value(it.key()), it.value());
    }
    QVERIFY(sources.provider(valley));
    QFile personal(sentinel);
    QVERIFY(personal.open(QIODevice::ReadOnly));
    QCOMPARE(personal.readAll(), QByteArrayLiteral("personal cache"));
    personal.close();
    const auto key = restored.packages().first().toMap().value(QStringLiteral("key")).toString();
    const auto invalidUpdate = directory.filePath(QStringLiteral("invalid-update.osf"));
    QVERIFY(writeBytes(invalidUpdate, QByteArrayLiteral("invalid package")));
    QVERIFY(!restored.updatePackage(key, QUrl::fromLocalFile(invalidUpdate)));
    const auto invalidList = directory.filePath(QStringLiteral("invalid-list.osf"));
    QVERIFY(writeBytes(invalidList, MapDownloadFixtures::archiveBytes({{"items.json", manifest},
        {"map_sources.json", QByteArrayLiteral("{invalid")},
        {"rendering/valley.render.xml", valleyStyle}})));
    QVERIFY(!restored.updatePackage(key, QUrl::fromLocalFile(invalidList)));
    const auto oversizedList = directory.filePath(QStringLiteral("oversized-list.osf"));
    QVERIFY(writeBytes(oversizedList, MapDownloadFixtures::archiveBytes({{"items.json", manifest},
        {"map_sources.json", QByteArray(8 * 1024 * 1024 + 1, ' ')},
        {"rendering/valley.render.xml", valleyStyle}})));
    QVERIFY(!restored.updatePackage(key, QUrl::fromLocalFile(oversizedList)));
    QVERIFY(restored.setStylePluginEnabled(plugin, true));
    QVERIFY(sources.provider(pluginDatabase));
    QCOMPARE(sources.provider(pluginDatabase)->localCachePath, cachePath);
    const auto afterReenable = snapshotTiles();
    for (auto it = beforeDisable.cbegin(); it != beforeDisable.cend(); ++it) {
        QVERIFY2(afterReenable.contains(it.key()), qPrintable(it.key()));
        QCOMPARE(afterReenable.value(it.key()), it.value());
    }
    // Rejected updates must leave the original source usable by the map.
    QVERIFY(sources.install(pluginDatabase));
    QVERIFY(map->setOnlineRasterSource(MapView::BaseRaster, &sources, pluginDatabase));
    map->setMapSource(MapView::OnlineRaster);
    QCOMPARE(map->mapSource(), MapView::OnlineRaster);
    QCOMPARE(map->onlineRasterSource(MapView::BaseRaster), pluginDatabase);
    QCOMPARE(map->onlineBaseTitle(), QStringLiteral("Online database"));
    QCOMPARE(map->onlineRasterSource(MapView::UnderlayRaster), valley);
    QVERIFY(personal.open(QIODevice::ReadOnly));
    QCOMPARE(personal.readAll(), QByteArrayLiteral("personal cache"));
    personal.close();
    QVERIFY(restored.setStylePluginEnabled(plugin, false));
    QVERIFY(restored.updatePackage(key, QUrl::fromLocalFile(package)));
    QVERIFY(restored.setStylePluginEnabled(plugin, true));
    QVERIFY(sources.provider(pluginDatabase));
    QVERIFY(restored.setStylePluginEnabled(plugin, false));
    QVERIFY(restored.removePackage(key));
    QVERIFY(!sources.provider(pluginDatabase));
    QVERIFY(sources.provider(valley));
}
