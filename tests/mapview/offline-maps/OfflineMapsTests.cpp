#include <OsmAndCore/QtExtensions.h>
#include <OsmAndCore/Utilities.h>

#include "OfflineMapsTest.h"
#include "mapview/CheckedTouch.h"
#include "mapview/map/RasterTestSupport.h"
#include "mapview/MainWindow.h"
#include "mapview/TestSupport.h"
#include "map/MapView.h"
#include "offline-maps/MapDownloads.h"
#include "fixtures/MapDownloadFixtures.h"
#include "map/MapSession.h"
#include "location/MapLocation.h"
#include "backup/PlaceBackup.h"
#include "backup/CloudBackup.h"

#include <QAccessible>
#include <QByteArray>
#include <QImage>
#include <QColor>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QProcessEnvironment>
#include <QQmlApplicationEngine>
#include <QQmlComponent>
#include <QQuickWindow>
#include <QSettings>
#include <QTemporaryDir>
#include <QTcpServer>
#include <QTcpSocket>
#include <QtTest>

using namespace MapViewTestSupport;









void OfflineMapsTest::opensDrawerUpdateCountWithTouch()
{
    using namespace MapDownloadFixtures;
    constexpr qint64 mapTimestamp = 1704067200000;
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QVERIFY(writeFile(directory.filePath(QStringLiteral("Monaco_europe.wiki.obf")),
                      QByteArray::fromHex("0802") + obfDateField(mapTimestamp - 60000)
                          + QByteArray::fromHex("800202")));
    const auto body = archiveBytes("index.xml",
        "<osmand_regions><wiki type=\"wikimap\" name=\"Monaco_europe_2.wiki.obf.zip\" timestamp=\""
        + QByteArray::number(mapTimestamp) + "\"/></osmand_regions>", true);
    QTcpServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    connect(&server, &QTcpServer::newConnection, &server, [&] {
        auto *socket = server.nextPendingConnection();
        connect(socket, &QTcpSocket::readyRead, socket, [socket, body] {
            socket->readAll();
            socket->write("HTTP/1.1 200 OK\r\nContent-Length: " + QByteArray::number(body.size())
                          + "\r\nConnection: close\r\n\r\n" + body);
            socket->disconnectFromHost();
        });
    });
    MapDownloads downloads(directory.path(), QUrl(QStringLiteral("http://127.0.0.1:%1/index").arg(server.serverPort())));
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("downloads"), QVariant::fromValue(&downloads)},
                                           {QStringLiteral("width"), 390}, {QStringLiteral("height"), 720}});
    QVERIFY(window);
    auto *touch = QTest::createTouchDevice();
    auto *menu = sceneItem(window->contentItem(), QStringLiteral("compactMapMenu"));
    QVERIFY(menu && menu->isVisible());
    QVERIFY(CheckedTouch::tapControl(window, touch, menu));
    auto *drawer = window->findChild<QObject *>(QStringLiteral("mainDrawer"));
    QVERIFY(drawer);
    QTRY_VERIFY(drawer->property("opened").toBool());
    auto *row = sceneItem(window->contentItem(), QStringLiteral("compactDrawerAction-offlineMapsAction"));
    QVERIFY(row && row->isVisible());
    QCOMPARE(row->property("text").toString(), QStringLiteral("Offline maps"));
    saveScreenshot(window, QStringLiteral("phone-drawer-before-catalog.png"));

    QVERIFY(CheckedTouch::tapControl(window, touch, row));
    waitForLayers(window);
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("offlineMapType")));
    QTRY_COMPARE(downloads.drawerUpdateCount(), 1);
    auto *back = window->findChild<QObject *>(QStringLiteral("closeOfflineMapsAction"));
    QVERIFY(back && QMetaObject::invokeMethod(back, "trigger"));
    waitForLayers(window);
    QTRY_VERIFY(menu->isVisible() && !drawer->property("opened").toBool());
    QVERIFY(CheckedTouch::tapControl(window, touch, menu));
    QTRY_VERIFY(drawer->property("opened").toBool());
    row = sceneItem(window->contentItem(), QStringLiteral("compactDrawerAction-offlineMapsAction"));
    QVERIFY(row && row->isVisible());
    QCOMPARE(row->property("text").toString(), QStringLiteral("Offline maps (1)"));
    saveScreenshot(window, QStringLiteral("phone-drawer-offline-count.png"));
    QVERIFY(CheckedTouch::tapControl(window, touch, row));
    waitForLayers(window);
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("offlineMapType")));
}

void OfflineMapsTest::navigatesDownloadRegionsOnPhone()
{
    using namespace MapDownloadFixtures;
    QTemporaryDir directory;
    const auto catalog = directory.filePath(QStringLiteral("index.gz"));
    QVERIFY(writeFile(catalog, archiveBytes("index.xml",
        "<osmand_regions><region type=\"map\" name=\"France_europe_2.obf.zip\"/></osmand_regions>", true)));
    MapDownloads downloads(directory.path(), QUrl::fromLocalFile(catalog));
    downloads.setRegions({{QStringLiteral("europe"), {}, QStringLiteral("Europe"), {}},
                          {QStringLiteral("france"), QStringLiteral("europe"), QStringLiteral("France"), QStringLiteral("France_europe")}});
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("downloads"), QVariant::fromValue(&downloads)},
                                           {QStringLiteral("width"), 390}, {QStringLiteral("height"), 720}},
                                  MainWindowReady::Exposed);
    QVERIFY(window);
    auto *action = window->findChild<QObject *>(QStringLiteral("offlineMapsAction"));
    QVERIFY(action);
    QVERIFY(QMetaObject::invokeMethod(action, "trigger"));
    waitForLayers(window);
    auto *touch = QTest::createTouchDevice();
    const auto row = [window] { return sceneItem(window->contentItem(), QStringLiteral("offlineMapRow")); };
    const auto storage = [window] { return sceneItem(window->contentItem(), QStringLiteral("offlineStorageSummary")); };
    QTRY_VERIFY(storage() && storage()->isVisible());
    const auto *available = sceneItem(window->contentItem(), QStringLiteral("offlineStorageAvailable"));
    QVERIFY(available && available->property("text").toString().startsWith(QStringLiteral("Free ")));
    const auto *usage = sceneItem(window->contentItem(), QStringLiteral("offlineStorageUsage"));
    QVERIFY(usage && usage->isVisible());
    saveScreenshot(window, QStringLiteral("phone-offline-storage-downloads.png"));
    QTRY_VERIFY(row() && row()->isVisible());
    QVERIFY(CheckedTouch::tapControl(window, touch, row()));
    QTRY_COMPARE(downloads.regionTitle(), QStringLiteral("Europe"));
    QTRY_VERIFY(row() && row()->isVisible());
    QVERIFY(CheckedTouch::tapControl(window, touch, row()));
    QTRY_COMPARE(downloads.regionTitle(), QStringLiteral("France"));
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("offlineMapDetailsButton")));
    saveScreenshot(window, QStringLiteral("phone-offline-regions.png"));
    auto *back = sceneItem(window->contentItem(), QStringLiteral("offlineRegionBack"));
    QVERIFY(back && back->isVisible());
    QVERIFY(CheckedTouch::tapControl(window, touch, back));
    QTRY_COMPARE(downloads.regionTitle(), QStringLiteral("Europe"));

    const auto local = [window] { return sceneItem(window->contentItem(), QStringLiteral("localMapsTab")); };
    QTRY_VERIFY(local() && local()->isVisible());
    QVERIFY(CheckedTouch::tapControl(window, touch, local()));
    QTRY_COMPARE(downloads.view(), MapDownloads::LocalMaps);
    QTRY_VERIFY(storage() && !storage()->isVisible());
    const auto updates = [window] { return sceneItem(window->contentItem(), QStringLiteral("mapUpdatesTab")); };
    QTRY_VERIFY(updates() && updates()->isVisible());
    QVERIFY(CheckedTouch::tapControl(window, touch, updates()));
    QTRY_COMPARE(downloads.view(), MapDownloads::Updates);
    QTRY_VERIFY(storage() && storage()->isVisible());
    saveScreenshot(window, QStringLiteral("phone-offline-storage-updates.png"));
}

void OfflineMapsTest::opensDownloadDetailsOnPhone()
{
    using namespace MapDownloadFixtures;
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto catalog = directory.filePath(QStringLiteral("index.gz"));
    QVERIFY(writeFile(catalog, archiveBytes("index.xml",
        "<osmand_regions><region type=\"map\" name=\"Monaco_europe_2.obf.zip\" "
        "containerSize=\"100\" contentSize=\"200\" timestamp=\"1767225600000\"/>"
        "<region type=\"map\" name=\"Undated_2.obf.zip\"/></osmand_regions>", true)));
    MapDownloads downloads(directory.path(), QUrl::fromLocalFile(catalog));
    downloads.setFilter(QStringLiteral("Monaco"));
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("downloads"), QVariant::fromValue(&downloads)},
                                           {QStringLiteral("width"), 390}, {QStringLiteral("height"), 720}},
                                  MainWindowReady::Exposed);
    QVERIFY(window);
    auto *action = window->findChild<QObject *>(QStringLiteral("offlineMapsAction"));
    QVERIFY(action);
    QVERIFY(QMetaObject::invokeMethod(action, "trigger"));
    waitForLayers(window);
    const auto button = [window] { return sceneItem(window->contentItem(), QStringLiteral("offlineMapDetailsButton")); };
    QTRY_VERIFY(button() && button()->isVisible());
    auto *detailsAccessible = QAccessible::queryAccessibleInterface(button());
    QVERIFY(detailsAccessible);
    QCOMPARE(detailsAccessible->text(QAccessible::Name), QStringLiteral("Details for Monaco europe"));
    auto *touch = QTest::createTouchDevice();
    const auto position = sceneCenter(button());
    QTest::touchEvent(window, touch).press(0, position, window);
    QTest::touchEvent(window, touch).release(0, position, window);
    auto *dialog = window->findChild<QObject *>(QStringLiteral("offlineMapDetailsDialog"));
    QVERIFY(dialog);
    QTRY_VERIFY(dialog->property("opened").toBool());
    QVERIFY(dialog->property("title").toString().contains(QStringLiteral("Monaco")));
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("offlineMapDetailsDownload")));
    auto *date = sceneItem(window->contentItem(), QStringLiteral("offlineMapDetailsDate"));
    QVERIFY(date);
    QTRY_VERIFY(date->isVisible());
    QCOMPARE(date->property("text").toString(),
             QStringLiteral("Map date: %1").arg(QLocale().toString(
                 QDateTime::fromMSecsSinceEpoch(1767225600000).date(), QLocale::ShortFormat)));
    QVERIFY(dialog->setProperty("archiveName", QStringLiteral("Undated_2.obf.zip")));
    QTRY_VERIFY(!date->isVisible());
    QVERIFY(date->property("text").toString().isEmpty());
    saveScreenshot(window, QStringLiteral("phone-offline-map-details.png"));
}

void OfflineMapsTest::opensInstalledMapOnPhone()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto path = directory.filePath(QStringLiteral("Test_region.obf"));
    QVERIFY(QFile::link(testMap().toLocalFile(), path));
    MapDownloads downloads(directory.path(), QUrl::fromLocalFile(directory.filePath(QStringLiteral("missing.gz"))));
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("downloads"), QVariant::fromValue(&downloads)},
                                           {QStringLiteral("width"), 390}, {QStringLiteral("height"), 720}},
                                  MainWindowReady::Exposed);
    QVERIFY(window);
    auto *action = window->findChild<QObject *>(QStringLiteral("offlineMapsAction"));
    QVERIFY(action);
    QVERIFY(QMetaObject::invokeMethod(action, "trigger"));
    QTRY_VERIFY(window->findChild<QQuickItem *>(QStringLiteral("regionFilter")));
    QTRY_VERIFY(!downloads.error().isEmpty());
    waitForLayers(window);
    const auto row = [window] { return sceneItem(window->contentItem(), QStringLiteral("offlineMapRow")); };
    QTRY_VERIFY(row() && row()->isVisible());
    saveScreenshot(window, QStringLiteral("phone-offline-maps.png"));
    const auto position = sceneCenter(row());
    auto *touch = QTest::createTouchDevice();
    QTest::touchEvent(window, touch).press(0, position, window);
    QTest::touchEvent(window, touch).release(0, position, window);
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    QTRY_COMPARE(map->openedMaps(), QList<QUrl>{QUrl::fromLocalFile(path)});
}

void OfflineMapsTest::managesLocalMapOnPhone()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto path = directory.filePath(QStringLiteral("Riga.obf"));
    QVERIFY(QFile::copy(testMap().toLocalFile(), path));
    const auto file = QUrl::fromLocalFile(path);
    const auto backup = directory.filePath(QStringLiteral("backup/Riga.obf"));
    const auto index = directory.filePath(QStringLiteral("index.gz"));
    QVERIFY(MapDownloadFixtures::writeFile(index, MapDownloadFixtures::archiveBytes(
        "index.xml", "<osmand_regions mapversion=\"1\"/>", true)));
    MapDownloads downloads(directory.path(), QUrl::fromLocalFile(index));
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("startupMaps"), QVariantList{file}},
                                           {QStringLiteral("downloads"), QVariant::fromValue(&downloads)},
                                           {QStringLiteral("width"), 390}, {QStringLiteral("height"), 720}},
                                  MainWindowReady::Exposed);
    QVERIFY(window);
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    QSettings settings(directory.filePath(QStringLiteral("state.ini")), QSettings::IniFormat);
    settings.setValue(QStringLiteral("map/files"), QStringList{path});
    MapSession session(*map, settings);
    QTRY_COMPARE(map->openedMaps(), QList<QUrl>{file});
    QTRY_VERIFY(map->zoom() > 0);
    const auto center = map->center();
    const auto zoom = map->zoom();
    QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject *>(QStringLiteral("offlineMapsAction")), "trigger"));
    waitForLayers(window);

    auto *touch = QTest::createTouchDevice();
    const auto tap = [window, touch](const QString &name) {
        const auto item = [&] { return sceneItem(window->contentItem(), name); };
        QTRY_VERIFY2(item() && item()->isVisible(), qPrintable(name));
        const auto position = sceneCenter(item());
        QTest::touchEvent(window, touch).press(0, position, window);
        QTest::touchEvent(window, touch).release(0, position, window);
    };
    tap(QStringLiteral("localMapsTab"));
    QTRY_COMPARE(downloads.view(), MapDownloads::LocalMaps);
    QTRY_VERIFY(downloads.activity().isEmpty());
    tap(QStringLiteral("backupRestoreMapButton"));
    QTRY_VERIFY(QFile::exists(backup));
    QTRY_VERIFY(map->openedMaps().isEmpty());
    QVERIFY(map->mapName().isEmpty());
    QTRY_VERIFY(settings.value(QStringLiteral("map/files")).toStringList().isEmpty());
    saveScreenshot(window, QStringLiteral("phone-local-map-backup.png"));

    tap(QStringLiteral("backupRestoreMapButton"));
    QTRY_COMPARE(map->openedMaps(), QList<QUrl>{file});
    QCOMPARE(map->zoom(), zoom);
    QVERIFY(QLineF(map->center(), center).length() < 0.00001);
    QVERIFY(!QFile::exists(backup));
    tap(QStringLiteral("deleteMapButton"));
    auto *dialog = window->findChild<QObject *>(QStringLiteral("deleteMapDialog"));
    QVERIFY(dialog);
    QTRY_VERIFY(dialog->property("opened").toBool());
    window->grabWindow();
    QVERIFY(QFile::exists(path));
    QTest::keyClick(window, Qt::Key_Escape);
    QTRY_VERIFY(!dialog->property("visible").toBool());
    QCOMPARE(map->openedMaps(), QList<QUrl>{file});
    QVERIFY(QFile::exists(path));
    tap(QStringLiteral("deleteMapButton"));
    QTRY_VERIFY(dialog->property("opened").toBool());
    tap(QStringLiteral("confirmDeleteMapButton"));
    QTRY_VERIFY(!QFile::exists(path));
    QTRY_VERIFY(map->openedMaps().isEmpty());
}

void OfflineMapsTest::includesManagedMapsOnRestore()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    const auto managed = QUrl::fromLocalFile(directory.filePath(QStringLiteral("Managed.obf")));
    QVERIFY(QFile::copy(testMap().toLocalFile(), managed.toLocalFile()));
    settings.setValue(QStringLiteral("map/files"), QStringList{testMap().toLocalFile()});
    const QPointF center(24.1, 56.95);
    settings.setValue(QStringLiteral("map/center"), center);
    settings.setValue(QStringLiteral("map/zoom"), 12);

    QQmlApplicationEngine engine(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *map = engine.rootObjects().constFirst()->findChild<MapView *>();
    QVERIFY(map);
    MapSession session(*map, settings);
    session.restore({managed});
    const QList<QUrl> expected{testMap(), managed};
    QTRY_COMPARE(map->openedMaps(), expected);
    QTRY_COMPARE(map->zoom(), 12.0f);
    QVERIFY(QLineF(map->center(), center).length() < 0.00001);
}

void OfflineMapsTest::protectsLinkedDownloadedTrackWithTouch()
{
    using namespace MapDownloadFixtures;
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto maps = directory.filePath(QStringLiteral("maps"));
    QVERIFY(QDir().mkpath(maps));
    QVERIFY(QDir().mkpath(directory.filePath(QStringLiteral("tracks"))));
    const auto track = directory.filePath(QStringLiteral("tracks/test.gpx"));
    const QByteArray gpx("<gpx version=\"1.1\" creator=\"test\"><wpt lat=\"48\" lon=\"11\"/></gpx>");
    const QByteArray markers("{\"markers\":[{\"trackFile\":\"test.gpx\"}],\"trackGroups\":{\"test.gpx\":[\"test\"]}}");
    QVERIFY(writeFile(track, gpx));
    QVERIFY(writeFile(directory.filePath(QStringLiteral("markers.json")), markers));
    const auto catalog = directory.filePath(QStringLiteral("index.gz"));
    QVERIFY(writeFile(catalog, archiveBytes("index.xml", "<osmand_regions/>", true)));
    MapDownloads downloads(maps, QUrl::fromLocalFile(catalog));
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("downloads"), QVariant::fromValue(&downloads)},
                                 {QStringLiteral("width"), 480}, {QStringLiteral("height"), 853}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window);
    window->showMaximized();
    QVERIFY(QTest::qWaitForWindowExposed(window));
    QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject *>(QStringLiteral("offlineMapsAction")), "trigger"));
    waitForLayers(window);
    auto *touch = QTest::createTouchDevice();
    const auto tap = [window, touch](const QString &name) {
        const auto item = [&] { return sceneItem(window->contentItem(), name); };
        QTRY_VERIFY(item() && item()->isVisible());
        const auto position = sceneCenter(item());
        QTest::touchEvent(window, touch).press(0, position, window);
        QTest::touchEvent(window, touch).release(0, position, window);
    };
    tap(QStringLiteral("localMapsTab"));
    QTRY_VERIFY(downloads.activity().isEmpty());
    tap(QStringLiteral("backupRestoreMapButton"));
    QTRY_VERIFY(!QFileInfo::exists(track));
    QVERIFY2(downloads.error().isEmpty(), qPrintable(downloads.error()));
    QFile input(directory.filePath(QStringLiteral("maps/backup/test.gpx")));
    QVERIFY(input.open(QIODevice::ReadOnly));
    QCOMPARE(input.readAll(), gpx);
    QFile markerFile(directory.filePath(QStringLiteral("markers.json")));
    QVERIFY(markerFile.open(QIODevice::ReadOnly));
    const auto archived = QJsonDocument::fromJson(markerFile.readAll()).object();
    QVERIFY(archived.value(QStringLiteral("archivedTracks")).toObject().contains(QStringLiteral("test.gpx")));
    QTest::qWait(500);
    saveScreenshot(window, QStringLiteral("phone-linked-track-backup.png"));
    delete window;
    QCoreApplication::processEvents();
}

void OfflineMapsTest::validatesRasterCatalogZoomDefaults()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto image = RasterTestSupport::pngTile(QColor(Qt::blue).rgb(), QImage::Format_ARGB32);
    QVERIFY(!image.isEmpty());
    MapCatalog::Entry entry;
    entry.type = MapCatalog::Type::Sqlite;
    entry.fileName = QStringLiteral("raster.sqlitedb");
    const auto source = directory.filePath(QStringLiteral("source.sqlitedb"));
    const auto target = directory.filePath(entry.fileName);
    const auto install = [&](int zoom, const QString &minimum) {
        {
            RasterTestSupport::ScopedSqliteConnection db(QStringLiteral("zoom-fixture"), source);
            if (!db.database.open())
                return false;
            QSqlQuery query(db.database);
            if (!query.exec(QStringLiteral("DROP TABLE IF EXISTS info"))
                || !query.exec(QStringLiteral("DROP TABLE IF EXISTS tiles"))
                || !query.exec(QStringLiteral("CREATE TABLE info(tilenumbering%1)")
                    .arg(minimum.isEmpty() ? QString() : QStringLiteral(",minzoom")))
                || !query.exec(QStringLiteral("INSERT INTO info VALUES('simple'%1)")
                    .arg(minimum.isEmpty() ? QString() : QStringLiteral(",") + minimum))
                || !query.exec(QStringLiteral("CREATE TABLE tiles(x,y,z,image)")))
                return false;
            query.prepare(QStringLiteral("INSERT INTO tiles VALUES(0,0,?,?)"));
            query.addBindValue(zoom);
            query.addBindValue(image);
            if (!query.exec())
                return false;
        }
        return true;
    };
    QVERIFY(install(1, {}));
    QVERIFY(MapCatalog::installArchive(source, entry, directory.path()).isEmpty());
    MapView map;
    QVERIFY(map.setLocalRasterSource(MapView::BaseRaster, QUrl::fromLocalFile(target)));
    QFile prior(target);
    QVERIFY(prior.open(QIODevice::ReadOnly));
    const auto original = prior.readAll();
    prior.close();
    QVERIFY(install(0, {}));
    QVERIFY(!MapCatalog::installArchive(source, entry, directory.path()).isEmpty());
    QVERIFY(prior.open(QIODevice::ReadOnly));
    QCOMPARE(prior.readAll(), original);
    prior.close();
    QVERIFY(map.setLocalRasterSource(MapView::BaseRaster, QUrl::fromLocalFile(target)));
    QVERIFY(install(0, QStringLiteral("0")));
    QVERIFY(MapCatalog::installArchive(source, entry, directory.path()).isEmpty());
    QVERIFY(map.setLocalRasterSource(MapView::BaseRaster, QUrl::fromLocalFile(target)));
}

void OfflineMapsTest::preservesRasterOnFailedUpdateWithTouch()
{
    using namespace MapDownloadFixtures;
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto source = directory.filePath(QStringLiteral("source.sqlitedb"));
    const auto image = RasterTestSupport::pngTile(QColor(Qt::blue).rgb(), QImage::Format_ARGB32);
    QVERIFY(!image.isEmpty());
    {
        RasterTestSupport::ScopedSqliteConnection db(QStringLiteral("touch-raster"), source);
        QVERIFY(db.database.open());
        QSqlQuery query(db.database);
        QVERIFY(query.exec(QStringLiteral("CREATE TABLE tiles (x INTEGER, y INTEGER, z INTEGER, image BLOB)")));
        query.prepare(QStringLiteral("INSERT INTO tiles VALUES (0,0,17,?)"));
        query.addBindValue(image);
        QVERIFY(query.exec());
    }
    QFile valid(source);
    QVERIFY(valid.open(QIODevice::ReadOnly));
    const auto bytes = valid.readAll();
    valid.close();
    const auto installed = directory.filePath(QStringLiteral("Hillshade terrain.sqlitedb"));
    QVERIFY(writeFile(installed, bytes));
    QVERIFY(writeFile(source, QByteArray("invalid")));
    const auto catalog = directory.filePath(QStringLiteral("index.gz"));
    QVERIFY(writeFile(catalog, archiveBytes("index.xml",
        "<osmand_regions><region type=\"hillshade\" name=\"terrain.sqlitedb\" "
        "timestamp=\"4102444800000\"/></osmand_regions>", true)));
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    MapDownloads downloads(directory.path(), QUrl::fromLocalFile(catalog), QUrl::fromLocalFile(source));
    downloads.setSettings(settings);
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("downloads"), QVariant::fromValue(&downloads)},
                                 {QStringLiteral("width"), 480}, {QStringLiteral("height"), 853}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window);
    window->showMaximized();
    QVERIFY(QTest::qWaitForWindowExposed(window));
    QTRY_VERIFY(window->visibility() == QWindow::Maximized || window->visibility() == QWindow::FullScreen);
    QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject *>(QStringLiteral("offlineMapsAction")), "trigger"));
    auto *pageStack = window->property("pageStack").value<QObject *>();
    QVERIFY(pageStack);
    auto *layers = pageStack->property("layers").value<QObject *>();
    QVERIFY(layers);
    QTRY_VERIFY(!layers->property("busy").toBool());
    QTRY_VERIFY(downloads.activity().isEmpty());
    downloads.setCatalogType(int(MapCatalog::Type::Hillshade));
    auto *touch = QTest::createTouchDevice();
    const auto button = [window] { return sceneItem(window->contentItem(), QStringLiteral("updateMapButton")); };
    QTRY_VERIFY(button() && button()->isVisible());
    QVERIFY(downloads.error().isEmpty());
    QSignalSpy transferFinished(&downloads, &MapDownloads::transferFinished);
    QVERIFY(transferFinished.isValid());
    QVERIFY(CheckedTouch::tapControl(window, touch, button()));
    QTRY_COMPARE(transferFinished.size(), 1);
    QVERIFY(!transferFinished.constFirst().constFirst().toString().isEmpty());
    QCOMPARE(transferFinished.constFirst().constFirst().toString(), downloads.error());
    QTRY_VERIFY(downloads.activity().isEmpty());
    auto *errorMessage = window->findChild<QObject *>(QStringLiteral("offlineMapsError"));
    QVERIFY(errorMessage);
    QTRY_COMPARE(errorMessage->property("text").toString(), downloads.error());
    QTest::qWait(500); // Allow the inline-message reveal animation to finish before capturing.
    saveScreenshot(window, QStringLiteral("phone-raster-update-failure.png"));
    QFile retained(installed);
    QVERIFY(retained.open(QIODevice::ReadOnly));
    QCOMPARE(retained.readAll(), bytes);
    delete window;
    QCoreApplication::processEvents();
}

void OfflineMapsTest::retriesOfflineDownloadAfterRestartWithTouch()
{
    using namespace MapDownloadFixtures;
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QFile source(testMap().toLocalFile());
    QVERIFY(source.open(QIODevice::ReadOnly));
    const auto bytes = source.readAll();
    const auto zip = archiveBytes("New_region_2.obf", bytes, false);
    const auto archive = directory.filePath(QStringLiteral("download.zip"));
    const auto catalog = directory.filePath(QStringLiteral("index.gz"));
    const auto settingsPath = directory.filePath(QStringLiteral("settings.ini"));
    const auto id = QStringLiteral("New_region_2.obf.zip");
    QVERIFY(writeFile(catalog, archiveBytes("index.xml",
        "<osmand_regions><region type=\"map\" name=\"New_region_2.obf.zip\" contentSize=\""
        + QByteArray::number(bytes.size()) + "\" containerSize=\"" + QByteArray::number(zip.size())
        + "\"/></osmand_regions>", true)));
    {
        QSettings settings(settingsPath, QSettings::IniFormat);
        MapDownloads downloads(directory.path(), QUrl::fromLocalFile(catalog), QUrl::fromLocalFile(archive));
        downloads.setSettings(settings);
        downloads.refresh();
        QTRY_VERIFY(downloads.activity().isEmpty());
        downloads.download(id);
        QTRY_VERIFY(downloads.activity().isEmpty());
        QVERIFY(!downloads.error().isEmpty());
        QCOMPARE(downloads.recoverableDownload(), id);
    }
    QVERIFY(writeFile(archive, zip));
    QSettings settings(settingsPath, QSettings::IniFormat);
    MapDownloads downloads(directory.path(), QUrl::fromLocalFile(catalog), QUrl::fromLocalFile(archive));
    downloads.setSettings(settings);
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("downloads"), QVariant::fromValue(&downloads)},
                                 {QStringLiteral("width"), 390}, {QStringLiteral("height"), 720}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window);
    QVERIFY(QTest::qWaitForWindowExposed(window));
    QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject *>(QStringLiteral("offlineMapsAction")), "trigger"));
    waitForLayers(window);
    QTRY_VERIFY(downloads.activity().isEmpty());
    const auto button = [window] { return sceneItem(window->contentItem(), QStringLiteral("retryOfflineDownload")); };
    QTRY_VERIFY(button() && button()->isVisible());
    saveScreenshot(window, QStringLiteral("phone-offline-retry.png"));
    auto *touch = QTest::createTouchDevice();
    const auto position = sceneCenter(button());
    QTest::touchEvent(window, touch).press(0, position, window);
    QTest::touchEvent(window, touch).release(0, position, window);
    QTRY_VERIFY(downloads.activity().isEmpty());
    QVERIFY2(downloads.error().isEmpty(), qPrintable(downloads.error()));
    QVERIFY(downloads.recoverableDownload().isEmpty());
    QVERIFY(QFile::exists(directory.filePath(QStringLiteral("New_region.obf"))));
    // Let queued renderer reports release their OBF collections before the
    // application starts destroying its event queue.
    delete window;
    QCoreApplication::processEvents();
}

void OfflineMapsTest::activatesNewDownloadOnPhone_data()
{
    QTest::addColumn<bool>("validArchive");
    QTest::addColumn<bool>("metered");
    QTest::addColumn<bool>("lowSpace");
    QTest::newRow("completed-download") << true << false << false;
    QTest::newRow("failed-download") << false << false << false;
    QTest::newRow("metered-download") << true << true << false;
    QTest::newRow("low-space-download") << true << false << true;
}

void OfflineMapsTest::sortsLocalResourcesWithTouch()
{
    using namespace MapDownloadFixtures;
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QVERIFY(QDir(directory.path()).mkpath(QStringLiteral("backup")));
    QVERIFY(writeFile(directory.filePath(QStringLiteral("A.obf")), "a"));
    QVERIFY(writeFile(directory.filePath(QStringLiteral("B.obf")), "123456"));
    QVERIFY(writeFile(directory.filePath(QStringLiteral("C.road.obf")), "123456789"));
    QVERIFY(writeFile(directory.filePath(QStringLiteral("backup/D.obf")), "1234567890"));
    for (int i = 0; i < 12; ++i)
        QVERIFY(writeFile(directory.filePath(QStringLiteral("backup/extra%1.obf").arg(i, 2, 10, QLatin1Char('0'))), "x"));
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    MapDownloads downloads(directory.path());
    downloads.setSettings(settings);
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("downloads"), QVariant::fromValue(&downloads)},
                                           {QStringLiteral("width"), 480}, {QStringLiteral("height"), 853}},
                                  MainWindowReady::Exposed);
    QVERIFY(window);
    auto *action = window->findChild<QObject *>(QStringLiteral("offlineMapsAction"));
    QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
    waitForLayers(window);
    auto *touch = QTest::createTouchDevice();
    auto *local = sceneItem(window->contentItem(), "localMapsTab");
    QTRY_VERIFY(local && local->isVisible());
    QVERIFY(CheckedTouch::tapControl(window, touch, local));
    QTRY_COMPARE(downloads.view(), MapDownloads::LocalMaps);
    auto *sort = sceneItem(window->contentItem(), "offlineLocalSort");
    QTRY_VERIFY(sort && sort->isVisible());
    revealControl(sort);
    QVERIFY(CheckedTouch::tapControl(window, touch, sort));
    auto *largest = sceneItem(window->contentItem(), "offlineLocalSort1");
    QTRY_VERIFY(largest && largest->isVisible());
    QVERIFY(CheckedTouch::tapControl(window, touch, largest));
    QTRY_COMPARE(downloads.localSort(), MapDownloads::LargestFirst);
    const int fileRole = downloads.roleNames().key("fileName");
    const int groupRole = downloads.roleNames().key("localGroup");
    QStringList names;
    QStringList groups;
    for (int i = 0; i < downloads.rowCount(); ++i) {
        names.append(downloads.data(downloads.index(i), fileRole).toString());
        groups.append(downloads.data(downloads.index(i), groupRole).toString());
    }
    QCOMPARE(names.mid(0, 4), (QStringList{"B.obf", "A.obf", "C.road.obf", "D.obf"}));
    QCOMPARE(groups.at(0), groups.at(1));
    QVERIFY(groups.at(1) != groups.at(2));
    QVERIFY(groups.at(2) != groups.at(3));
    QVERIFY(CheckedTouch::tapControl(window, touch, sort));
    auto *reverse = sceneItem(window->contentItem(), "offlineLocalSort2");
    QTRY_VERIFY(reverse && reverse->isVisible());
    QVERIFY(CheckedTouch::tapControl(window, touch, reverse));
    QTRY_COMPARE(downloads.localSort(), MapDownloads::NameDescending);
    auto *sortPopup = sort->property("popup").value<QObject *>();
    QVERIFY(sortPopup);
    QTRY_VERIFY(!sortPopup->property("visible").toBool());
    QCOMPARE(downloads.data(downloads.index(0), fileRole).toString(), QStringLiteral("B.obf"));
    QCOMPARE(downloads.data(downloads.index(1), fileRole).toString(), QStringLiteral("A.obf"));
    QCOMPARE(downloads.data(downloads.index(downloads.rowCount() - 1), fileRole).toString(), QStringLiteral("D.obf"));
    auto *sizeLabel = sceneItem(window->contentItem(), "offlineLocalSize");
    QTRY_VERIFY(sizeLabel && sizeLabel->isVisible());
    QVERIFY(!sizeLabel->property("text").toString().isEmpty());
    saveScreenshot(window, QStringLiteral("phone-offline-local-size-sort.png"));
    auto *list = sceneItem(window->contentItem(), "offlineMapsList");
    QVERIFY(list);
    QTRY_VERIFY(list->property("contentHeight").toReal() > list->height());
    QTRY_VERIFY(list->property("atYBeginning").toBool());
    saveScreenshot(window, QStringLiteral("phone-offline-local-reverse-top.png"));
    const auto swipe = [window, touch, list] {
        const auto start = list->mapToScene({list->width() * 0.45, list->height() * 0.85}).toPoint();
        const auto end = list->mapToScene({list->width() * 0.45, list->height() * 0.15}).toPoint();
        QTest::touchEvent(window, touch).press(0, start, window);
        for (int step = 1; step <= 8; ++step) {
            QTest::qWait(16);
            QTest::touchEvent(window, touch).move(0, start + (end - start) * step / 8, window);
        }
        QTest::touchEvent(window, touch).release(0, end, window);
        QTest::qWait(300);
    };
    for (int attempt = 0; attempt < 20 && !list->property("atYEnd").toBool(); ++attempt)
        swipe();
    QTRY_VERIFY(list->property("atYEnd").toBool());
    saveScreenshot(window, QStringLiteral("phone-offline-local-reverse-bottom.png"));
}

void OfflineMapsTest::activatesNewDownloadOnPhone()
{
    using namespace MapDownloadFixtures;
    QFETCH(bool, validArchive);
    QFETCH(bool, metered);
    QFETCH(bool, lowSpace);
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QFile source(testMap().toLocalFile());
    QVERIFY(source.open(QIODevice::ReadOnly));
    const auto zip = archiveBytes("New_region_2.obf", source.readAll(), false);
    const auto archive = directory.filePath(QStringLiteral("New_region_2.obf.zip"));
    const auto catalog = directory.filePath(QStringLiteral("index.gz"));
    QVERIFY(writeFile(archive, validArchive ? zip : QByteArray(zip.size(), 'x')));
    QVERIFY(writeFile(catalog, archiveBytes("index.xml",
        "<osmand_regions><group><region type=\"map\" name=\"New_region_2.obf.zip\" containerSize=\""
        + QByteArray::number(zip.size()) + "\"/></group></osmand_regions>", true)));

    MapDownloads downloads(directory.path(), QUrl::fromLocalFile(catalog), QUrl::fromLocalFile(archive));
    downloads.setMeteredConnectionProvider([metered] { return metered; });
    if (lowSpace)
        downloads.setAvailableSpaceProvider([&](const QString &) { return qint64(zip.size()); });
    QVERIFY(downloads.installedMaps().isEmpty());
    QQmlApplicationEngine engine;
    QQmlComponent notifications(&engine);
    notifications.setData(R"(
        import QtQml
        QtObject {
            property bool sawDownload
            property string resultTitle
            property string resultText
            signal available()
            signal unavailable(string message)
            signal action(string operation, string actionName)
            function update(operation, title, text, actions, progress) {
                if (operation === "download" && actions.includes("cancel"))
                    sawDownload = true
            }
            function remove(operation) {}
            function showResult(title, text) {
                resultTitle = title
                resultText = text
            }
        }
    )", QUrl());
    std::unique_ptr<QObject> notificationFixture(notifications.create());
    QVERIFY2(notificationFixture, qPrintable(notifications.errorString()));
    auto *window = loadMainWindow(engine, {{QStringLiteral("downloads"), QVariant::fromValue(&downloads)},
                                           {QStringLiteral("backgroundNotifications"), QVariant::fromValue(notificationFixture.get())},
                                           {QStringLiteral("startupMaps"), QVariantList{testMap()}},
                                           {QStringLiteral("width"), 390}, {QStringLiteral("height"), 720}},
                                  MainWindowReady::Exposed);
    QVERIFY(window);
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    QTRY_VERIFY(map->zoom() > 0);
    const auto center = map->center();
    const auto zoom = map->zoom();
    auto *planner = map->routePlanner();
    planner->beginTo(center, {});
    QCOMPARE(planner->state(), RoutePlanner::PickStart);

    auto *action = window->findChild<QObject *>(QStringLiteral("offlineMapsAction"));
    QVERIFY(action);
    QVERIFY(QMetaObject::invokeMethod(action, "trigger"));
    const auto row = [window] { return sceneItem(window->contentItem(), QStringLiteral("offlineMapRow")); };
    QTRY_VERIFY(row() && row()->isEnabled());
    waitForLayers(window);
    auto *touch = QTest::createTouchDevice();
    const auto tapWhenReady = [window, touch](const char *name) {
        QQuickItem *item = nullptr;
        return QTest::qWaitFor([&] {
            item = sceneItem(window->contentItem(), QString::fromLatin1(name));
            return item && item->isVisible() && item->isEnabled();
        }) && CheckedTouch::tapControl(window, touch, item);
    };
    QVERIFY(tapWhenReady("offlineMapType"));
    QVERIFY(tapWhenReady("offlineMapType1"));
    QCOMPARE(downloads.catalogType(), int(MapCatalog::Type::Roads));
    QTRY_VERIFY(!row() || !row()->isVisible());
    QVERIFY(tapWhenReady("offlineMapType"));
    QVERIFY(tapWhenReady("offlineMapType0"));
    QTRY_COMPARE(downloads.catalogType(), int(MapCatalog::Type::Standard));
    QTRY_VERIFY(row() && row()->isEnabled() && row()->isVisible());
    connect(&downloads, &MapDownloads::stateChanged, window, [&] {
        if (downloads.canCancel())
            window->hide();
    });
    saveScreenshot(window, QStringLiteral("phone-nested-catalog.png"));
    QVERIFY(notificationFixture->setProperty("sawDownload", false)); // Ignore catalog refresh notifications.
    QVERIFY(CheckedTouch::tapControl(window, touch, row()));
    if (lowSpace) {
        auto *dialog = window->findChild<QObject *>(QStringLiteral("lowSpaceDownloadDialog"));
        QVERIFY(dialog);
        QTRY_VERIFY(dialog->property("opened").toBool());
        QVERIFY(downloads.activity().isEmpty());
        saveScreenshot(window, QStringLiteral("phone-low-space-download.png"));
        QVERIFY(tapWhenReady("cancelLowSpaceMapDownload"));
        QTRY_VERIFY(!dialog->property("opened").toBool());
        QVERIFY(downloads.installedMaps().isEmpty());
        QVERIFY(downloads.activity().isEmpty());
        QVERIFY(!notificationFixture->property("sawDownload").toBool());
        QVERIFY(CheckedTouch::tapControl(window, touch, row()));
        QTRY_VERIFY(dialog->property("opened").toBool());
        QVERIFY(tapWhenReady("confirmLowSpaceMapDownload"));
    }
    if (metered) {
        auto *dialog = window->findChild<QObject *>(QStringLiteral("meteredDownloadDialog"));
        QVERIFY(dialog);
        QTRY_VERIFY(dialog->property("opened").toBool());
        QVERIFY(downloads.activity().isEmpty());
        QVERIFY(downloads.installedMaps().isEmpty());
        QVERIFY(tapWhenReady("cancelMeteredMapDownload"));
        QTRY_VERIFY(!dialog->property("opened").toBool());
        QVERIFY(downloads.activity().isEmpty());
        QVERIFY(!notificationFixture->property("sawDownload").toBool());
        QVERIFY(CheckedTouch::tapControl(window, touch, row()));
        QTRY_VERIFY(dialog->property("opened").toBool());
        QVERIFY(tapWhenReady("confirmMeteredMapDownload"));
    }
    QTRY_VERIFY(notificationFixture->property("sawDownload").toBool());
    if (!validArchive) {
        QTRY_COMPARE(notificationFixture->property("resultTitle").toString(), QStringLiteral("Download failed"));
        QVERIFY(!downloads.error().isEmpty());
        QCOMPARE(notificationFixture->property("resultText").toString(), downloads.error());
        QVERIFY(downloads.installedMaps().isEmpty());
        QVERIFY(QTest::qWaitForWindowExposed(window));
        return;
    }

    const auto installed = QUrl::fromLocalFile(directory.filePath(QStringLiteral("New_region.obf")));
    QTRY_COMPARE(downloads.installedMaps(), QList<QUrl>{installed});
    QTRY_COMPARE(notificationFixture->property("resultTitle").toString(), QStringLiteral("Download complete"));
    QVERIFY(notificationFixture->property("resultText").toString().isEmpty());
    QVERIFY(QTest::qWaitForWindowExposed(window));

    QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject *>(QStringLiteral("closeOfflineMapsAction")), "trigger"));
    waitForLayers(window);
    const QList<QUrl> expected{testMap(), installed};
    QTRY_COMPARE(map->openedMaps(), expected);
    QCOMPARE(map->zoom(), zoom);
    QVERIFY(QLineF(map->center(), center).length() < 0.00001);
    QCOMPARE(planner->state(), RoutePlanner::PickStart);
    saveScreenshot(window, QStringLiteral("phone-managed-maps.png"));
}

void OfflineMapsTest::updatesOpenMapOnPhone()
{
    using namespace MapDownloadFixtures;
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QFile source(QStringLiteral(OSMLIN_TEST_MAP));
    QVERIFY(source.open(QIODevice::ReadOnly));
    const auto oldMap = source.readAll();
    // This fixture ends with versionConfirm; override its date immediately before that field.
    const auto versionConfirm = QByteArray::fromHex("800202");
    QVERIFY(oldMap.endsWith(versionConfirm));
    constexpr qint64 timestamp = 1767225600000;
    const auto update = oldMap.chopped(versionConfirm.size()) + obfDateField(timestamp) + versionConfirm;
    const auto path = directory.filePath(QStringLiteral("Test_region.obf"));
    const auto file = QUrl::fromLocalFile(path);
    const auto zip = archiveBytes("Test_region_2.obf", update, false);
    const auto zipPath = directory.filePath(QStringLiteral("Test_region_2.obf.zip"));
    const auto indexPath = directory.filePath(QStringLiteral("index.gz"));
    QVERIFY(writeFile(path, oldMap));
    QVERIFY(writeFile(zipPath, zip));
    QVERIFY(writeFile(indexPath, archiveBytes("index.xml",
        "<osmand_regions><region type=\"map\" name=\"Test_region_2.obf.zip\" timestamp=\""
        + QByteArray::number(timestamp) + "\" containerSize=\"" + QByteArray::number(zip.size())
        + "\" contentSize=\"" + QByteArray::number(update.size()) + "\"/></osmand_regions>", true)));

    MapDownloads downloads(directory.path(), QUrl::fromLocalFile(indexPath), QUrl::fromLocalFile(zipPath));
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("downloads"), QVariant::fromValue(&downloads)},
                                           {QStringLiteral("startupMaps"), QVariantList{file}},
                                           {QStringLiteral("width"), 390}, {QStringLiteral("height"), 720}},
                                  MainWindowReady::Exposed);
    QVERIFY(window);
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    QTRY_COMPARE(map->openedMaps(), QList<QUrl>{file});
    QTRY_VERIFY(hasMapDetail(mapImage(window)));
    const auto initialZoom = map->zoom();
    const QPointF middle(map->width() / 2, map->height() / 2);
    map->beginGesture(middle);
    map->moveGesture(middle + QPointF(25, 20), 1);
    map->endGesture();
    QTRY_VERIFY(map->zoom() > initialZoom);
    const auto center = map->center();
    const auto zoom = map->zoom();
    map->restoreOrientation(MapView::ManualRotation, 27, 27);
    QTRY_COMPARE(map->azimuth(), 27.0f);
    map->search()->setQuery(QStringLiteral("56.95, 24.1"));
    QTRY_COMPARE(map->search()->rowCount(), 1);
    map->openMaps({QUrl::fromLocalFile(directory.filePath(QStringLiteral("missing.obf")))});
    QTRY_VERIFY(!map->error().isEmpty());
    QCOMPARE(map->openedMaps(), QList<QUrl>{file});

    auto *action = window->findChild<QObject *>(QStringLiteral("offlineMapsAction"));
    QVERIFY(action);
    QVERIFY(QMetaObject::invokeMethod(action, "trigger"));
    QTRY_COMPARE(downloads.updateCount(), 1);
    auto *tab = sceneItem(window->contentItem(), QStringLiteral("mapUpdatesTab"));
    QVERIFY(tab);
    waitForLayers(window);
    auto *touch = QTest::createTouchDevice();
    const auto tabCenter = sceneCenter(tab);
    QTest::touchEvent(window, touch).press(0, tabCenter, window);
    QTest::touchEvent(window, touch).release(0, tabCenter, window);
    QTRY_COMPARE(downloads.view(), MapDownloads::Updates);
    auto *updateAll = sceneItem(window->contentItem(), QStringLiteral("updateAllMapsButton"));
    QVERIFY(updateAll && updateAll->isVisible());
    const auto updateButton = [window] {
        return sceneItem(window->contentItem(), QStringLiteral("updateMapButton"));
    };
    QTRY_VERIFY(updateButton() && updateButton()->isVisible());
    saveScreenshot(window, QStringLiteral("phone-map-updates.png"));
    const auto buttonCenter = sceneCenter(updateButton());
    QSignalSpy installed(&downloads, &MapDownloads::mapInstalled);
    QSignalSpy searchRefreshed(map->search(), &MapSearch::modelReset);
    QTest::touchEvent(window, touch).press(0, buttonCenter, window);
    QTest::touchEvent(window, touch).release(0, buttonCenter, window);
    QTRY_COMPARE(installed.size(), 1);
    QCOMPARE(downloads.updateCount(), 0);
    QVERIFY(downloads.error().isEmpty());
    QCOMPARE(MapCatalog::installedTimestamp(path), timestamp);

    auto *back = window->findChild<QObject *>(QStringLiteral("closeOfflineMapsAction"));
    QVERIFY(back);
    QVERIFY(QMetaObject::invokeMethod(back, "trigger"));
    QTRY_VERIFY(searchRefreshed.size() > 0);
    waitForLayers(window);
    QTRY_VERIFY(hasMapDetail(mapImage(window)));
    QCOMPARE(map->openedMaps(), QList<QUrl>{file});
    QCOMPARE(map->zoom(), zoom);
    QCOMPARE(map->azimuth(), 27.0f);
    QVERIFY(QLineF(map->center(), center).length() < 0.00001);
    QVERIFY(map->error().isEmpty());
}

void OfflineMapsTest::appliesLiveMapUpdateWithTouch()
{
    using namespace MapDownloadFixtures;
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto path = directory.filePath("Test_region.obf");
    QVERIFY(QFile::copy(testMap().toLocalFile(), path));
    const auto base = QUrl::fromLocalFile(path);
    const auto timestamp = MapCatalog::installedTimestamp(path) + 1;
    const auto bytes = liveObf("Test_region_26_11_29", timestamp);
    const auto gzip = archiveBytes("patch", bytes, true);
    const auto gzipPath = directory.filePath("patch.obf.gz");
    const auto feedPath = directory.filePath("live.xml");
    const auto catalogPath = directory.filePath("index.gz");
    QVERIFY(writeFile(gzipPath, gzip));
    QVERIFY(writeFile(feedPath, "<updates>"
        + liveIndexEntry("Test_region", "26_11_29", gzip.size(), bytes.size(), timestamp) + "</updates>"));
    QVERIFY(writeFile(catalogPath, archiveBytes("index.xml", "<osmand_regions/>", true)));

    QSettings settings(directory.filePath("settings.ini"), QSettings::IniFormat);
    MapDownloads downloads(directory.path(), QUrl::fromLocalFile(catalogPath),
                           QUrl::fromLocalFile(gzipPath), QUrl::fromLocalFile(feedPath));
    downloads.setSettings(settings);
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{"downloads", QVariant::fromValue(&downloads)}, {"startupMaps", QVariantList{base}},
                                           {"width", 390}, {"height", 720}});
    QVERIFY(window);
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    QTRY_COMPARE(map->openedMaps(), QList<QUrl>{base});
    QTRY_VERIFY(hasMapDetail(mapImage(window)));
    const auto center = map->center();
    const auto zoom = map->zoom();
    const auto title = map->mapName();

    auto *action = window->findChild<QObject *>(QStringLiteral("offlineMapsAction"));
    QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
    waitForLayers(window);
    auto *touch = QTest::createTouchDevice();
    const auto tap = [window, touch](const QString &name) {
        const auto *control = sceneItem(window->contentItem(), name);
        QTRY_VERIFY2((control = sceneItem(window->contentItem(), name)) && control->isVisible()
                         && control->isEnabled(), qPrintable(name));
        window->grabWindow();
        const auto position = sceneCenter(control);
        QVERIFY2(window->contentItem()->contains(position), qPrintable(name));
        QTest::touchEvent(window, touch).press(0, position, window);
        QTest::touchEvent(window, touch).release(0, position, window);
    };
    tap(QStringLiteral("localMapsTab"));
    QTRY_COMPARE(downloads.view(), MapDownloads::LocalMaps);
    QTRY_VERIFY(downloads.activity().isEmpty());
    tap(QStringLiteral("automaticLiveUpdates"));
    QTRY_VERIFY(!downloads.automaticLiveUpdates());
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("updateLiveMapButton")));
    window->grabWindow();
    saveScreenshot(window, QStringLiteral("phone-live-map-updates.png"));
    tap(QStringLiteral("updateLiveMapButton"));
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("checkLiveMapButton")));
    const auto lastCheck = [window] { return sceneItem(window->contentItem(), QStringLiteral("lastSuccessfulLiveUpdate")); };
    const auto nextCheck = [window] { return sceneItem(window->contentItem(), QStringLiteral("nextScheduledLiveUpdate")); };
    QTRY_VERIFY(lastCheck() && nextCheck());
    QCOMPARE(lastCheck()->property("text").toString(), QStringLiteral("No successful checks yet."));
    QVERIFY(!nextCheck()->isVisible());
    window->grabWindow();
    saveScreenshot(window, QStringLiteral("phone-live-map-schedule.png"));
    tap(QStringLiteral("checkLiveMapButton"));
    const auto patch = QUrl::fromLocalFile(directory.filePath("live/Test_region_26_11_29.live.obf"));
    QTRY_COMPARE(downloads.installedMaps(), (QList<QUrl>{base, patch}));
    QVERIFY2(downloads.error().isEmpty(), qPrintable(downloads.error()));
    tap(QStringLiteral("updateLiveMapButton"));
    QTRY_VERIFY(lastCheck() && lastCheck()->property("text").toString().startsWith(QStringLiteral("Last successful check:")));
    auto *dataThrough = sceneItem(window->contentItem(), QStringLiteral("liveUpdateDataThrough"));
    QVERIFY(dataThrough);
    QTRY_VERIFY(dataThrough->isVisible());
    QCOMPARE(downloads.liveUpdatePreferences(QStringLiteral("Test_region.obf"))
                 .value(QStringLiteral("dataThrough")).toDateTime().toMSecsSinceEpoch(), timestamp);
    tap(QStringLiteral("liveUpdatesFrequency"));
    tap(QStringLiteral("liveUpdatesFrequency2"));
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("liveUpdatesWifiOnly")));
    tap(QStringLiteral("liveUpdatesWifiOnly"));
    saveScreenshot(window, QStringLiteral("phone-live-map-schedule.png"));
    tap(QStringLiteral("saveLiveUpdateSchedule"));
    QTRY_COMPARE(downloads.liveUpdatePreferences(QStringLiteral("Test_region.obf")).value("frequency").toInt(), 2);
    QVERIFY(downloads.liveUpdatePreferences(QStringLiteral("Test_region.obf")).value("wifiOnly").toBool());
    tap(QStringLiteral("automaticLiveUpdates"));
    QTRY_VERIFY(downloads.automaticLiveUpdates());
    tap(QStringLiteral("updateLiveMapButton"));
    QTRY_VERIFY(nextCheck() && nextCheck()->isVisible());
    QVERIFY(nextCheck()->property("text").toString().startsWith(QStringLiteral("Next scheduled check:")));
    tap(QStringLiteral("checkLiveMapButton"));
    QTRY_VERIFY(downloads.activity().isEmpty());
    auto *back = window->findChild<QObject *>(QStringLiteral("closeOfflineMapsAction"));
    QVERIFY(back && QMetaObject::invokeMethod(back, "trigger"));
    waitForLayers(window);
    QTRY_COMPARE(map->openedMaps(), (QList<QUrl>{base, patch}));
    QCOMPARE(map->mapName(), title);
    QCOMPARE(map->zoom(), zoom);
    QVERIFY(QLineF(map->center(), center).length() < 0.00001);
    QVERIFY(map->error().isEmpty());
    QTRY_VERIFY(hasMapDetail(mapImage(window)));
}
