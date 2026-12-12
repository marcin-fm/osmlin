#include <OsmAndCore/QtExtensions.h>
#include <OsmAndCore/Utilities.h>

#include "MapViewTest.h"
#include "mapview/TestSupport.h"
#include "map/MapView.h"
#include "offline-maps/MapDownloads.h"
#include "fixtures/MapDownloadFixtures.h"
#include "map/MapSession.h"
#include "location/MapLocation.h"
#include "places/Favorites.h"
#include "tracks/Tracks.h"
#include "backup/PlaceBackup.h"
#include "backup/CloudBackup.h"
#include "storage/StorageLocation.h"
#include "plugins/PluginPackages.h"

#include <QAccessible>
#include <QByteArray>
#include <QBuffer>
#include <QImage>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QInputMethodEvent>
#include <QLocale>
#include <QProcess>
#include <QProcessEnvironment>
#include <QQmlApplicationEngine>
#include <QQmlComponent>
#include <QQuickWindow>
#include <QScopeGuard>
#include <QSettings>
#include <QTemporaryDir>
#include <QTcpServer>
#include <QTcpSocket>
#include <QtTest>

using namespace MapViewTestSupport;

static void resetFirstRunSettings()
{
    QSettings settings;
    settings.remove(QStringLiteral("firstRun"));
    settings.sync();
}

void MapViewTest::firstRunWaitsForPositionUpdate()
{
    const auto now = QDateTime::currentDateTimeUtc().addSecs(-10);
    const auto fix = [now](double lon, int seconds) {
        return QGeoPositionInfo(QGeoCoordinate(48, lon), now.addSecs(seconds));
    };
    for (int scenario = 0; scenario < 6; ++scenario) {
        resetFirstRunSettings();
        QTemporaryDir directory;
        MapDownloads downloads(directory.path());
        auto *source = new TestPositionSource;
        if (scenario != 5)
            source->cached = fix(2, 1);
        MapLocation location(source);
        if (scenario == 0) {
            QVERIFY(location.startUpdates());
            QVERIFY(location.coordinate().isValid()); // Cached display remains available elsewhere.
        } else if (scenario == 1) {
            source->synchronous = fix(3, 2);
        } else if (scenario == 2) {
            location.beginSimulation();
            location.setSimulatedFix(fix(4, 3));
        } else if (scenario == 3) {
            location.setEstimatedFix(fix(5, 4));
        }
        QQmlApplicationEngine engine;
        engine.setInitialProperties({{QStringLiteral("downloads"), QVariant::fromValue(&downloads)},
                                     {QStringLiteral("location"), QVariant::fromValue(&location)},
                                     {QStringLiteral("firstRun"), true},
                                     {QStringLiteral("width"), 390}, {QStringLiteral("height"), 720}});
        engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
        QCOMPARE(engine.rootObjects().size(), 1);
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
        QVERIFY(window && QTest::qWaitForWindowExposed(window));
        auto *button = sceneItem(window->contentItem(), "firstRunLocation");
        QTRY_VERIFY(button && button->isVisible());
        QVERIFY(QMetaObject::invokeMethod(button, "clicked"));
        if (scenario == 1) {
            QTRY_VERIFY(!window->property("firstRunLocating").toBool());
            QTRY_VERIFY(sceneItem(window->contentItem(), "skipFirstRunDownload"));
        } else {
            QVERIFY(window->property("firstRunLocating").toBool());
            if (scenario == 5) {
                emit source->positionUpdated(QGeoPositionInfo(QGeoCoordinate(48, 9), now.addSecs(-3600)));
                QVERIFY(window->property("firstRunLocating").toBool());
                QVERIFY(!location.fix().isValid());
            }
            if (scenario == 4) {
                auto *timer = window->findChild<QObject *>("firstRunLocationTimer");
                QVERIFY(timer);
                QVERIFY(QMetaObject::invokeMethod(timer, "triggered"));
                QVERIFY(window->property("firstRunLocationTimedOut").toBool());
                emit source->positionUpdated(fix(7, 5));
                QVERIFY(!window->property("firstRunLocating").toBool());
                QVERIFY(button->isVisible());
                QVERIFY(QMetaObject::invokeMethod(button, "clicked"));
                QVERIFY(window->property("firstRunLocating").toBool());
            }
            if (scenario == 4) {
                // Retry must ignore the older cached fix and accept a callback at
                // the same timestamp as the device fix received after timeout.
                emit source->positionUpdated(source->cached);
                QVERIFY(window->property("firstRunLocating").toBool());
                emit source->positionUpdated(fix(7, 5));
            } else if (scenario == 5) {
                emit source->positionUpdated(fix(2, 1));
            } else {
                // Same timestamp as the existing device fix still counts as a callback.
                emit source->positionUpdated(source->cached);
            }
            QTRY_VERIFY(!window->property("firstRunLocating").toBool());
            QTRY_VERIFY(sceneItem(window->contentItem(), "skipFirstRunDownload"));
        }
        QSettings settings;
        QCOMPARE(settings.value(QStringLiteral("firstRun/longitude")).toDouble(),
                 scenario == 1 ? 3.0 : scenario == 4 ? 7.0 : 2.0);
    }
    resetFirstRunSettings();
}

void MapViewTest::firstRunLocationDeniedAndRetry()
{
    resetFirstRunSettings();
    QTemporaryDir directory;
    const auto index = directory.filePath("index.gz");
    QVERIFY(MapDownloadFixtures::writeFile(index, MapDownloadFixtures::archiveBytes(
        "index.xml", "<osmand_regions><region type=\"map\" name=\"France_europe_2.obf.zip\"/>"
        "<region type=\"map\" name=\"Germany_europe_2.obf.zip\"/></osmand_regions>", true)));
    MapDownloads downloads(directory.path(), QUrl::fromLocalFile(index));
    const auto center = OsmAnd::Utilities::convertLatLonTo31({48.0, 2.0});
    const int x = center.x, y = center.y;
    downloads.setRegions({{QStringLiteral("france"), {}, QStringLiteral("France"),
                           QStringLiteral("France_europe"),
                           {{{x - 1000, y - 1000}, {x + 1000, y - 1000},
                             {x + 1000, y + 1000}, {x - 1000, y + 1000}}}}});
    downloads.refresh();
    QTRY_COMPARE(downloads.rowCount(), 2);
    auto *source = new TestPositionSource;
    MapLocation location(source);
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("downloads"), QVariant::fromValue(&downloads)},
                                 {QStringLiteral("location"), QVariant::fromValue(&location)},
                                 {QStringLiteral("firstRun"), true},
                                 {QStringLiteral("width"), 390}, {QStringLiteral("height"), 720}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window && QTest::qWaitForWindowExposed(window));
    const auto button = [window] { return sceneItem(window->contentItem(), "firstRunLocation"); };
    QTRY_VERIFY(button() && button()->isVisible());
    auto *touch = QTest::createTouchDevice();
    const auto tap = [&](QQuickItem *item) {
        const auto point = sceneCenter(item);
        QTest::touchEvent(window, touch).press(0, point, window);
        QTest::touchEvent(window, touch).release(0, point, window);
    };
    tap(button());
    QTRY_VERIFY(window->property("firstRunLocating").toBool());
    emit source->errorOccurred(QGeoPositionInfoSource::AccessError);
    QTRY_VERIFY(!window->property("firstRunLocating").toBool());
    QVERIFY(window->property("firstRunLocationTimedOut").toBool());
    QCOMPARE(location.message(), QStringLiteral("Location access is unavailable. Check location permissions and services."));
    QVERIFY(button()->isEnabled());
    tap(button());
    QTRY_VERIFY(window->property("firstRunLocating").toBool());
    source->report(QPointF(2.0, 48.0), 1);
    QTRY_VERIFY(!window->property("firstRunLocating").toBool());
    QTRY_VERIFY(sceneItem(window->contentItem(), "skipFirstRunDownload"));
    QTRY_COMPARE(downloads.rowCount(), 1);
    const auto fileNameRole = downloads.roleNames().key("fileName");
    QCOMPARE(downloads.data(downloads.index(0), fileNameRole).toString(),
             QStringLiteral("France_europe.obf"));
    const auto browseAll = [window] { return sceneItem(window->contentItem(), "firstRunBrowseAll"); };
    QTRY_VERIFY(browseAll() && browseAll()->isVisible());
    waitForLayers(window);
    saveScreenshot(window, QStringLiteral("phone-first-run-nearby-map.png"));
    revealControl(browseAll());
    tap(browseAll());
    QTRY_COMPARE(downloads.rowCount(), 2);
    QTRY_VERIFY(!window->property("firstRunNearby").toBool());
    QVERIFY(window->property("firstRun").toBool());
    downloads.setRegions({});
    QVERIFY(QMetaObject::invokeMethod(window, "openFirstRunMaps", Q_ARG(QVariant, true), Q_ARG(QVariant, QVariant())));
    QTRY_VERIFY(window->property("firstRunNearbyFallback").toBool());
    QVERIFY(!window->property("firstRunNearby").toBool());
    QTRY_COMPARE(downloads.rowCount(), 2);
    auto *fallback = sceneItem(window->contentItem(), "firstRunNearbyFallback");
    QTRY_VERIFY(fallback && fallback->isVisible());
    QVERIFY(fallback->property("text").toString().contains(QStringLiteral("not necessarily nearby")));
    downloads.setRegions({{QStringLiteral("france"), {}, QStringLiteral("France"),
                           QStringLiteral("France_europe"),
                           {{{x - 1000, y - 1000}, {x + 1000, y - 1000},
                             {x + 1000, y + 1000}, {x - 1000, y + 1000}}}}});
    QVERIFY(QMetaObject::invokeMethod(window, "openFirstRunMaps", Q_ARG(QVariant, true), Q_ARG(QVariant, QVariant())));
    QTRY_VERIFY(window->property("firstRunNearby").toBool());
    auto *filter = sceneItem(window->contentItem(), "regionFilter");
    QTRY_VERIFY(filter && filter->isVisible());
    filter->forceActiveFocus();
    QTest::keyClick(window, Qt::Key_G);
    QTRY_VERIFY(!window->property("firstRunNearby").toBool());
    QTRY_COMPARE(downloads.filter(), QStringLiteral("g"));
    resetFirstRunSettings();
}

void MapViewTest::firstRunDownloadsRegionsAndRetries()
{
    const auto fixture = qEnvironmentVariable("OSMLIN_TEST_REGIONS");
    if (fixture.isEmpty())
        QSKIP("Set OSMLIN_TEST_REGIONS to the upstream regions.ocbf fixture");
    resetFirstRunSettings();
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto old = qgetenv("OSMLIN_REGIONS_FILE");
    const bool wasSet = qEnvironmentVariableIsSet("OSMLIN_REGIONS_FILE");
    qputenv("OSMLIN_REGIONS_FILE", directory.filePath("regions.ocbf").toUtf8());
    const auto index = directory.filePath("index.gz");
    QVERIFY(MapDownloadFixtures::writeFile(index, MapDownloadFixtures::archiveBytes(
        "index.xml", "<osmand_regions><region type=\"map\" name=\"Angola_africa_2.obf.zip\"/></osmand_regions>", true)));
    MapDownloads downloads(directory.path(), QUrl::fromLocalFile(index));
    downloads.setRegionDownloadUrl(QUrl::fromLocalFile(directory.filePath("missing.ocbf")));
    downloads.refresh();
    QTRY_COMPARE(downloads.rowCount(), 1);
    auto *source = new TestPositionSource;
    MapLocation location(source);
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("downloads"), QVariant::fromValue(&downloads)},
                                 {QStringLiteral("location"), QVariant::fromValue(&location)},
                                 {QStringLiteral("firstRun"), true},
                                 {QStringLiteral("width"), 480}, {QStringLiteral("height"), 853}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window && QTest::qWaitForWindowExposed(window));
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    map->setMapDownloads(&downloads);
    QVERIFY(!map->downloadedRegionsAvailable());
    QSignalSpy availabilityChanged(map, &MapView::downloadedRegionsAvailableChanged);
    auto *touch = QTest::createTouchDevice();
    const auto tap = [&](QQuickItem *item) {
        revealControl(item);
        const auto point = sceneCenter(item);
        QTest::touchEvent(window, touch).press(0, point, window);
        QTest::touchEvent(window, touch).release(0, point, window);
    };
    auto *locationButton = sceneItem(window->contentItem(), "firstRunLocation");
    QTRY_VERIFY(locationButton && locationButton->isVisible());
    tap(locationButton);
    source->report(QPointF(17.0, -12.0), 1);
    QTRY_VERIFY(window->property("firstRunNearbyFallback").toBool());
    QSettings pending;
    pending.sync();
    QVERIFY(pending.value(QStringLiteral("firstRun/nearbyPending")).toBool());
    waitForLayers(window);
    auto *button = sceneItem(window->contentItem(), "downloadRegionBoundaries");
    QTRY_VERIFY(button && button->isVisible());
    tap(button);
    QTRY_VERIFY(!downloads.regionDownloadActive() && !downloads.regionDownloadError().isEmpty());
    downloads.setRegionDownloadUrl(QUrl::fromLocalFile(fixture));
    tap(button);
    QTRY_VERIFY_WITH_TIMEOUT(downloads.regionBoundariesAvailable(), 30000);
    QVERIFY(map->downloadedRegionsAvailable());
    QCOMPARE(availabilityChanged.count(), 1);
    QTRY_VERIFY(window->property("firstRunNearby").toBool());
    QVERIFY(!window->property("firstRunNearbyFallback").toBool());
    pending.sync();
    QVERIFY(!pending.value(QStringLiteral("firstRun/nearbyPending")).toBool());
    saveScreenshot(window, QStringLiteral("phone-first-run-region-retry.png"));
    if (wasSet)
        qputenv("OSMLIN_REGIONS_FILE", old);
    else
        qunsetenv("OSMLIN_REGIONS_FILE");
    resetFirstRunSettings();
}

void MapViewTest::firstRunRestoreNavigation()
{
    resetFirstRunSettings();
    QTemporaryDir directory;
    MapDownloads downloads(directory.path(), QUrl::fromLocalFile(directory.filePath("missing.gz")));
    Favorites favorites(directory.filePath("favorites.gpx"));
    Tracks tracks(directory.filePath("tracks"));
    PlaceBackup backup(favorites, tracks);
    QSettings settings(directory.filePath("settings.ini"), QSettings::IniFormat);
    CloudBackup cloud(settings, QUrl("http://127.0.0.1:1/"));
    StorageLocation storage(settings, directory.path());
    auto *source = new TestPositionSource;
    MapLocation location(source);
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("downloads"), QVariant::fromValue(&downloads)},
                                 {QStringLiteral("location"), QVariant::fromValue(&location)},
                                 {QStringLiteral("storageLocation"), QVariant::fromValue(&storage)},
                                 {QStringLiteral("placeBackup"), QVariant::fromValue(&backup)},
                                 {QStringLiteral("cloudBackup"), QVariant::fromValue(&cloud)},
                                 {QStringLiteral("firstRun"), true},
                                 {QStringLiteral("width"), 390}, {QStringLiteral("height"), 720}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window && QTest::qWaitForWindowExposed(window));
    auto *touch = QTest::createTouchDevice();
    const auto tap = [&](QQuickItem *item) {
        const auto point = sceneCenter(item);
        QTest::touchEvent(window, touch).press(0, point, window);
        QTest::touchEvent(window, touch).release(0, point, window);
    };
    const auto file = [window] { return sceneItem(window->contentItem(), "firstRunRestoreFile"); };
    QTRY_VERIFY(file() && file()->isVisible());
    auto *locate = sceneItem(window->contentItem(), "firstRunLocation");
    QVERIFY(locate && QMetaObject::invokeMethod(locate, "clicked"));
    QVERIFY(window->property("firstRunLocating").toBool());
    tap(file());
    QTRY_VERIFY(window->property("firstRunRestoring").toBool());
    QVERIFY(!window->property("firstRunLocating").toBool());
    source->report(QPointF(2.0, 48.0), 1);
    QVERIFY(window->property("firstRunRestoring").toBool());
    QVERIFY(!sceneItem(window->contentItem(), "skipFirstRunDownload"));
    auto *dialog = window->findChild<QObject *>("placeBackupDialog");
    QVERIFY(dialog && QMetaObject::invokeMethod(dialog, "close"));
    QTRY_VERIFY(file() && file()->isVisible());
    QVERIFY(window->property("firstRun").toBool());
    locate = sceneItem(window->contentItem(), "firstRunLocation");
    QVERIFY(locate && QMetaObject::invokeMethod(locate, "clicked"));
    QVERIFY(window->property("firstRunLocating").toBool());
    auto *storageButton = sceneItem(window->contentItem(), "firstRunStorage");
    QVERIFY(storageButton && storageButton->isVisible());
    tap(storageButton);
    auto *storagePage = window->findChild<QObject *>("storageLocationPage");
    QTRY_VERIFY(storagePage);
    QVERIFY(!window->property("firstRunLocating").toBool());
    source->report(QPointF(4.0, 48.0), 3);
    QVERIFY(!sceneItem(window->contentItem(), "skipFirstRunDownload"));
    QVERIFY(QMetaObject::invokeMethod(storagePage, "closeRequested"));
    QTRY_VERIFY(file() && file()->isVisible());
    locate = sceneItem(window->contentItem(), "firstRunLocation");
    QVERIFY(locate && QMetaObject::invokeMethod(locate, "clicked"));
    QVERIFY(window->property("firstRunLocating").toBool());
    auto *cloudButton = sceneItem(window->contentItem(), "firstRunRestoreCloud");
    QVERIFY(cloudButton && cloudButton->isVisible());
    tap(cloudButton);
    QTRY_VERIFY(window->property("firstRunRestoring").toBool());
    QVERIFY(!window->property("firstRunLocating").toBool());
    source->report(QPointF(3.0, 48.0), 2);
    QVERIFY(!sceneItem(window->contentItem(), "skipFirstRunDownload"));
    auto *cloudPage = window->findChild<QObject *>("cloudBackupPage");
    QVERIFY(cloudPage && QMetaObject::invokeMethod(cloudPage, "closeRequested"));
    QTRY_VERIFY(file() && file()->isVisible());
    QVERIFY(window->property("firstRun").toBool());
}

void MapViewTest::firstRunContinueKeepsDownload()
{
    resetFirstRunSettings();
    QTcpServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    connect(&server, &QTcpServer::newConnection, &server, [&] {
        auto *request = server.nextPendingConnection();
        connect(request, &QTcpSocket::readyRead, request, [request] {
            request->readAll();
            request->write("HTTP/1.1 200 OK\r\nContent-Length: 1000000\r\nConnection: keep-alive\r\n\r\n"
                           "partial map archive");
            request->flush();
        });
    });
    QTemporaryDir directory;
    const auto index = directory.filePath("index.gz");
    QVERIFY(MapDownloadFixtures::writeFile(index, MapDownloadFixtures::archiveBytes(
        "index.xml", "<osmand_regions><region type=\"map\" name=\"New_region_2.obf.zip\" "
        "containerSize=\"1000000\"/></osmand_regions>", true)));
    MapDownloads downloads(directory.path(), QUrl::fromLocalFile(index),
                           QUrl(QStringLiteral("http://127.0.0.1:%1").arg(server.serverPort())));
    downloads.refresh();
    QTRY_COMPARE(downloads.rowCount(), 1);
    downloads.download("New_region_2.obf.zip");
    QTRY_VERIFY(downloads.canCancel());
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("downloads"), QVariant::fromValue(&downloads)},
                                 {QStringLiteral("firstRun"), true},
                                 {QStringLiteral("width"), 390}, {QStringLiteral("height"), 720}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window && QTest::qWaitForWindowExposed(window));
    auto *touch = QTest::createTouchDevice();
    const auto tap = [&](QQuickItem *item) {
        const auto point = sceneCenter(item);
        QTest::touchEvent(window, touch).press(0, point, window);
        QTest::touchEvent(window, touch).release(0, point, window);
    };
    const auto manual = [window] { return sceneItem(window->contentItem(), "firstRunManual"); };
    QTRY_VERIFY(manual() && manual()->isVisible());
    tap(manual());
    waitForLayers(window);
    const auto progress = [window] { return sceneItem(window->contentItem(), "mapDownloadProgress"); };
    QTRY_VERIFY(progress() && progress()->isVisible());
    QTRY_VERIFY(progress()->property("value").toReal() > 0);
    QVERIFY(progress()->property("value").toReal() < 1);
    QVERIFY(!progress()->property("indeterminate").toBool());
    saveScreenshot(window, QStringLiteral("phone-first-run-download-progress.png"));
    auto *setup = window->findChild<QObject *>(QStringLiteral("firstRunDialog"));
    QVERIFY(setup);
    QTRY_VERIFY(!setup->property("visible").toBool());
    const auto skip = [window] { return sceneItem(window->contentItem(), "skipFirstRunDownload"); };
    QTRY_VERIFY(skip() && skip()->isVisible() && skip()->isEnabled());
    QCOMPARE(skip()->property("text").toString(), QStringLiteral("Continue"));
    QVERIFY(!window->grabWindow().isNull());
    QVERIFY(window->contentItem()->contains(sceneCenter(skip())));
    tap(skip());
    QTRY_VERIFY(!window->property("firstRun").toBool());
    QVERIFY(downloads.canCancel());
    downloads.cancel();
}

void MapViewTest::firstRunDownloadCancelAndStorage()
{
    resetFirstRunSettings();
    QTcpServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    connect(&server, &QTcpServer::newConnection, &server, [&] {
        auto *request = server.nextPendingConnection();
        connect(request, &QTcpSocket::readyRead, request, [request] {
            request->readAll();
            request->write("HTTP/1.1 200 OK\r\nContent-Length: 1000000\r\nConnection: keep-alive\r\n\r\n");
            request->flush();
        });
    });
    QTemporaryDir directory;
    const auto index = directory.filePath("index.gz");
    QVERIFY(MapDownloadFixtures::writeFile(index, MapDownloadFixtures::archiveBytes(
        "index.xml", "<osmand_regions><region type=\"map\" name=\"New_region_2.obf.zip\" "
        "containerSize=\"1000000\"/></osmand_regions>", true)));
    MapDownloads downloads(directory.path(), QUrl::fromLocalFile(index),
                           QUrl(QStringLiteral("http://127.0.0.1:%1").arg(server.serverPort())));
    downloads.refresh();
    QTRY_COMPARE(downloads.rowCount(), 1);
    QSettings settings(directory.filePath("storage.ini"), QSettings::IniFormat);
    StorageLocation storage(settings, directory.path());
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("downloads"), QVariant::fromValue(&downloads)},
                                 {QStringLiteral("storageLocation"), QVariant::fromValue(&storage)},
                                 {QStringLiteral("firstRun"), true},
                                 {QStringLiteral("width"), 390}, {QStringLiteral("height"), 720}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window && QTest::qWaitForWindowExposed(window));
    auto *touch = QTest::createTouchDevice();
    const auto tap = [&](QQuickItem *item) {
        const auto point = sceneCenter(item);
        QTest::touchEvent(window, touch).press(0, point, window);
        QTest::touchEvent(window, touch).release(0, point, window);
    };
    const auto manual = [window] { return sceneItem(window->contentItem(), "firstRunManual"); };
    QTRY_VERIFY(manual() && manual()->isVisible());
    tap(manual());
    waitForLayers(window);
    downloads.download("New_region_2.obf.zip");
    QTRY_VERIFY(downloads.canCancel());
    const auto cancel = [window] { return sceneItem(window->contentItem(), "cancelDownloadButton"); };
    QTRY_VERIFY(cancel() && cancel()->isVisible());
    revealControl(cancel());
    tap(cancel());
    const auto confirm = [window] { return sceneItem(window->contentItem(), "confirmCancelDownloadButton"); };
    QTRY_VERIFY(confirm() && confirm()->isVisible());
    tap(confirm());
    QTRY_VERIFY(!downloads.canCancel());
    const auto storageButton = [window] { return sceneItem(window->contentItem(), "firstRunMapsStorage"); };
    QTRY_VERIFY(storageButton() && storageButton()->isVisible() && storageButton()->isEnabled());
    revealControl(storageButton());
    tap(storageButton());
    const auto storagePage = [window] { return window->findChild<QObject *>("storageLocationPage"); };
    QTRY_VERIFY(storagePage());
    QVERIFY(QMetaObject::invokeMethod(storagePage(), "closeRequested"));
    QTRY_VERIFY(storageButton() && storageButton()->isVisible());
    auto *setup = window->findChild<QObject *>("firstRunDialog");
    QVERIFY(setup && !setup->property("visible").toBool());
    QVERIFY(window->property("firstRun").toBool());
}

void MapViewTest::firstRunNearbyProcessRestart()
{
    const auto phase = qEnvironmentVariable("OSMLIN_TEST_RESTART_PHASE");
    const auto fixture = qEnvironmentVariable("OSMLIN_TEST_REGIONS");
    const auto directory = qEnvironmentVariable("OSMLIN_TEST_RESTART_DIR");
    if (phase.isEmpty() || fixture.isEmpty() || directory.isEmpty()
        || qEnvironmentVariableIsEmpty("OSMLIN_TEST_SETTINGS_DIR"))
        QSKIP("Requires private restart directories, phase and regions fixture");
    QVERIFY(phase == QStringLiteral("write") || phase == QStringLiteral("read"));
    const auto index = directory + QStringLiteral("/index.gz");
    QVERIFY(MapDownloadFixtures::writeFile(index, MapDownloadFixtures::archiveBytes(
        "index.xml", "<osmand_regions><region type=\"map\" name=\"Angola_africa_2.obf.zip\"/></osmand_regions>", true)));
    qputenv("OSMLIN_REGIONS_FILE", (directory + QStringLiteral("/regions.ocbf")).toUtf8());
    MapDownloads downloads(directory, QUrl::fromLocalFile(index));
    downloads.setRegionDownloadUrl(QUrl::fromLocalFile(fixture));
    downloads.refresh();
    QTRY_COMPARE(downloads.rowCount(), 1);
    auto *source = new TestPositionSource;
    MapLocation location(source);
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("downloads"), QVariant::fromValue(&downloads)},
                                 {QStringLiteral("location"), QVariant::fromValue(&location)},
                                 {QStringLiteral("firstRun"), true},
                                 {QStringLiteral("width"), 480}, {QStringLiteral("height"), 853}});
    if (phase == QStringLiteral("write"))
        resetFirstRunSettings();
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window && QTest::qWaitForWindowExposed(window));
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    map->setMapDownloads(&downloads);
    auto *touch = QTest::createTouchDevice();
    const auto tap = [&](QQuickItem *item) {
        revealControl(item);
        const auto point = sceneCenter(item);
        QTest::touchEvent(window, touch).press(0, point, window);
        QTest::touchEvent(window, touch).release(0, point, window);
    };
    if (phase == QStringLiteral("write")) {
        auto *button = sceneItem(window->contentItem(), "firstRunLocation");
        QTRY_VERIFY(button && button->isVisible());
        tap(button);
        source->report(QPointF(17.0, -12.0), 1);
        QTRY_VERIFY(window->property("firstRunNearbyFallback").toBool());
        QSettings settings;
        settings.sync();
        QVERIFY(settings.value(QStringLiteral("firstRun/nearbyPending")).toBool());
        return;
    }
    QSettings settings;
    QVERIFY(settings.value(QStringLiteral("firstRun/nearbyPending")).toBool());
    QTRY_VERIFY(window->property("firstRunNearbyFallback").toBool());
    waitForLayers(window);
    auto *button = sceneItem(window->contentItem(), "downloadRegionBoundaries");
    QTRY_VERIFY(button && button->isVisible());
    tap(button);
    QTRY_VERIFY_WITH_TIMEOUT(downloads.regionBoundariesAvailable(), 30000);
    QTRY_VERIFY(window->property("firstRunNearby").toBool());
    QTRY_COMPARE(downloads.rowCount(), 1);
    const auto archiveRole = downloads.roleNames().key(QByteArrayLiteral("archiveName"), -1);
    QVERIFY(archiveRole >= 0);
    QVERIFY(downloads.data(downloads.index(0), archiveRole).toString().contains(
        QStringLiteral("Angola"), Qt::CaseInsensitive));
    settings.sync();
    QVERIFY(!settings.value(QStringLiteral("firstRun/nearbyPending")).toBool());
    saveScreenshot(window, QStringLiteral("phone-nearby-process-restart.png"));
}

void MapViewTest::firstRunManualNavigationCancelsNearby()
{
    const auto fixture = qEnvironmentVariable("OSMLIN_TEST_REGIONS");
    if (fixture.isEmpty())
        QSKIP("Set OSMLIN_TEST_REGIONS to the upstream regions.ocbf fixture");
    const auto old = qgetenv("OSMLIN_REGIONS_FILE");
    const bool wasSet = qEnvironmentVariableIsSet("OSMLIN_REGIONS_FILE");
    for (int scenario = 0; scenario < 6; ++scenario) {
        resetFirstRunSettings();
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        qputenv("OSMLIN_REGIONS_FILE", directory.filePath("regions.ocbf").toUtf8());
        QSettings settings;
        settings.setValue(QStringLiteral("firstRun/stage"), QStringLiteral("maps"));
        settings.setValue(QStringLiteral("firstRun/nearbyPending"), true);
        settings.setValue(QStringLiteral("firstRun/latitude"), -12.0);
        settings.setValue(QStringLiteral("firstRun/longitude"), 17.0);
        settings.sync();
        const auto index = directory.filePath("index.gz");
        QVERIFY(MapDownloadFixtures::writeFile(index, MapDownloadFixtures::archiveBytes(
            "index.xml", "<osmand_regions><region type=\"map\" name=\"Manual_2.obf.zip\"/></osmand_regions>", true)));
        MapDownloads downloads(directory.path(), QUrl::fromLocalFile(index),
                               QUrl::fromLocalFile(directory.filePath("missing-download")));
        if (scenario == 1) {
            downloads.setRegions({{QStringLiteral("manual"), {}, QStringLiteral("Manual region"),
                                   QStringLiteral("Manual"), {}}});
        }
        downloads.refresh();
        QTRY_COMPARE(downloads.rowCount(), 1);
        downloads.setRegionDownloadUrl(QUrl::fromLocalFile(fixture));
        QQmlApplicationEngine engine;
        engine.setInitialProperties({{QStringLiteral("downloads"), QVariant::fromValue(&downloads)},
                                     {QStringLiteral("firstRun"), true},
                                     {QStringLiteral("width"), 480}, {QStringLiteral("height"), 853}});
        engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
        QCOMPARE(engine.rootObjects().size(), 1);
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
        QVERIFY(window && QTest::qWaitForWindowExposed(window));
        QTRY_VERIFY(window->property("firstRunNearbyFallback").toBool());
        waitForLayers(window);
        const char *targetName = scenario == 0 ? "localMapsTab" : scenario == 1 || scenario == 4 ? "offlineMapRow"
            : scenario == 5 ? "offlineMapDetailsButton"
            : scenario == 2 ? "regionFilter" : "offlineMapType";
        auto *target = sceneItem(window->contentItem(), targetName);
        QTRY_VERIFY(target && target->isVisible());
        revealControl(target);
        bool manualDownloadStarted = false;
        connect(&downloads, &MapDownloads::stateChanged, &downloads, [&] {
            if (downloads.activity().contains(QStringLiteral("Manual")))
                manualDownloadStarted = true;
        });
        auto *touch = QTest::createTouchDevice();
        const auto point = sceneCenter(target);
        QTest::touchEvent(window, touch).press(0, point, window);
        QTest::touchEvent(window, touch).release(0, point, window);
        if (scenario == 5) {
            auto *download = sceneItem(window->contentItem(), QStringLiteral("offlineMapDetailsDownload"));
            QTRY_VERIFY(download && download->isVisible());
            const auto downloadPoint = sceneCenter(download);
            QTest::touchEvent(window, touch).press(0, downloadPoint, window);
            QTest::touchEvent(window, touch).release(0, downloadPoint, window);
        }
        if (scenario == 2)
            QTest::keyClick(window, Qt::Key_M);
        if (scenario == 3) {
            auto *option = sceneItem(window->contentItem(), "offlineMapType1");
            QTRY_VERIFY(option && option->isVisible());
            const auto optionPoint = sceneCenter(option);
            QTest::touchEvent(window, touch).press(0, optionPoint, window);
            QTest::touchEvent(window, touch).release(0, optionPoint, window);
        }
        QTRY_VERIFY(!window->property("firstRunNearbyFallback").toBool());
        settings.sync();
        QVERIFY(!settings.value(QStringLiteral("firstRun/nearbyPending")).toBool());
        if (scenario == 0)
            QCOMPARE(downloads.view(), MapDownloads::LocalMaps);
        else if (scenario == 1)
            QCOMPARE(downloads.browsePath(), QStringList{QStringLiteral("manual")});
        else if (scenario == 2)
            QCOMPARE(downloads.filter(), QStringLiteral("m"));
        else if (scenario == 3)
            QCOMPARE(downloads.catalogType(), 1);
        else {
            QVERIFY(manualDownloadStarted);
            QCOMPARE(downloads.rowCount(), 1);
        }
        downloads.downloadRegionBoundaries();
        QTRY_VERIFY_WITH_TIMEOUT(downloads.regionBoundariesAvailable(), 30000);
        QVERIFY(!window->property("firstRunNearby").toBool());
        QVERIFY(!window->property("firstRunNearbyFallback").toBool());
        if (scenario == 0)
            QCOMPARE(downloads.view(), MapDownloads::LocalMaps);
        else if (scenario == 2)
            QCOMPARE(downloads.filter(), QStringLiteral("m"));
        else if (scenario == 3)
            QCOMPARE(downloads.catalogType(), 1);
        saveScreenshot(window, QStringLiteral("phone-nearby-manual-%1.png").arg(scenario));
    }
    if (wasSet)
        qputenv("OSMLIN_REGIONS_FILE", old);
    else
        qunsetenv("OSMLIN_REGIONS_FILE");
    resetFirstRunSettings();
}

void MapViewTest::firstRunManualAfterNearbyFallback()
{
    const auto fixture = qEnvironmentVariable("OSMLIN_TEST_REGIONS");
    if (fixture.isEmpty())
        QSKIP("Set OSMLIN_TEST_REGIONS to the upstream regions.ocbf fixture");
    resetFirstRunSettings();
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto old = qgetenv("OSMLIN_REGIONS_FILE");
    const bool wasSet = qEnvironmentVariableIsSet("OSMLIN_REGIONS_FILE");
    qputenv("OSMLIN_REGIONS_FILE", directory.filePath("regions.ocbf").toUtf8());
    const auto index = directory.filePath("index.gz");
    QVERIFY(MapDownloadFixtures::writeFile(index, MapDownloadFixtures::archiveBytes(
        "index.xml", "<osmand_regions><region type=\"map\" name=\"Angola_africa_2.obf.zip\"/></osmand_regions>", true)));
    MapDownloads downloads(directory.path(), QUrl::fromLocalFile(index));
    downloads.setRegionDownloadUrl(QUrl::fromLocalFile(fixture));
    downloads.refresh();
    QTRY_COMPARE(downloads.rowCount(), 1);
    auto *source = new TestPositionSource;
    MapLocation location(source);
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("downloads"), QVariant::fromValue(&downloads)},
                                 {QStringLiteral("location"), QVariant::fromValue(&location)},
                                 {QStringLiteral("firstRun"), true},
                                 {QStringLiteral("width"), 480}, {QStringLiteral("height"), 853}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window && QTest::qWaitForWindowExposed(window));
    auto *touch = QTest::createTouchDevice();
    const auto tap = [&](QQuickItem *item) {
        revealControl(item);
        const auto point = sceneCenter(item);
        QTest::touchEvent(window, touch).press(0, point, window);
        QTest::touchEvent(window, touch).release(0, point, window);
    };
    auto *locationButton = sceneItem(window->contentItem(), "firstRunLocation");
    QTRY_VERIFY(locationButton && locationButton->isVisible());
    tap(locationButton);
    source->report(QPointF(17.0, -12.0), 1);
    QTRY_VERIFY(window->property("firstRunNearbyFallback").toBool());
    waitForLayers(window);
    auto *back = window->findChild<QObject *>(QStringLiteral("closeOfflineMapsAction"));
    QVERIFY(back && QMetaObject::invokeMethod(back, "trigger"));
    auto *manual = sceneItem(window->contentItem(), "firstRunManual");
    QTRY_VERIFY(manual && manual->isVisible());
    QSettings settings;
    settings.sync();
    QVERIFY(!settings.value(QStringLiteral("firstRun/nearbyPending")).toBool());
    downloads.downloadRegionBoundaries();
    QTRY_VERIFY_WITH_TIMEOUT(downloads.regionBoundariesAvailable(), 30000);
    QVERIFY(!window->property("firstRunNearby").toBool());
    QVERIFY(!window->property("firstRunNearbyFallback").toBool());
    tap(manual);
    QTRY_VERIFY(!window->property("firstRunNearbyFallback").toBool());
    settings.sync();
    QVERIFY(!settings.value(QStringLiteral("firstRun/nearbyPending")).toBool());
    QVERIFY(!window->property("firstRunNearby").toBool());
    QVERIFY(!window->property("firstRunNearbyFallback").toBool());
    waitForLayers(window);
    saveScreenshot(window, QStringLiteral("phone-nearby-manual-after-back.png"));
    if (wasSet)
        qputenv("OSMLIN_REGIONS_FILE", old);
    else
        qunsetenv("OSMLIN_REGIONS_FILE");
    resetFirstRunSettings();
}

void MapViewTest::firstRunResumesMapSelection()
{
    resetFirstRunSettings();
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto oldRegionsFile = qgetenv("OSMLIN_REGIONS_FILE");
    const bool regionsFileWasSet = qEnvironmentVariableIsSet("OSMLIN_REGIONS_FILE");
    const auto restoreRegionsFile = qScopeGuard([&] {
        if (regionsFileWasSet)
            qputenv("OSMLIN_REGIONS_FILE", oldRegionsFile);
        else
            qunsetenv("OSMLIN_REGIONS_FILE");
    });
    const auto regionsPath = directory.filePath("regions.ocbf");
    QVERIFY(!regionsPath.isEmpty());
    qputenv("OSMLIN_REGIONS_FILE", regionsPath.toUtf8());
    MapDownloads downloads(directory.path(), QUrl::fromLocalFile(directory.filePath("missing.gz")));
    QCOMPARE(downloads.regionBoundariesPath(), regionsPath);
    QVERIFY(!downloads.regionBoundariesAvailable());
    {
        QQmlApplicationEngine engine;
        engine.setInitialProperties({{QStringLiteral("downloads"), QVariant::fromValue(&downloads)},
                                     {QStringLiteral("firstRun"), true},
                                     {QStringLiteral("width"), 390}, {QStringLiteral("height"), 720}});
        engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
        QCOMPARE(engine.rootObjects().size(), 1);
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
        QVERIFY(window && QTest::qWaitForWindowExposed(window));
        const auto manual = [window] { return sceneItem(window->contentItem(), "firstRunManual"); };
        QTRY_VERIFY(manual() && manual()->isVisible());
        auto *touch = QTest::createTouchDevice();
        const auto point = sceneCenter(manual());
        QTest::touchEvent(window, touch).press(0, point, window);
        QTest::touchEvent(window, touch).release(0, point, window);
        QTRY_VERIFY(sceneItem(window->contentItem(), "skipFirstRunDownload"));
        QSettings settings;
        settings.sync();
        QCOMPARE(settings.value(QStringLiteral("firstRun/stage")).toString(), QStringLiteral("maps"));
    }
    {
        QQmlApplicationEngine engine;
        engine.setInitialProperties({{QStringLiteral("downloads"), QVariant::fromValue(&downloads)},
                                     {QStringLiteral("firstRun"), true},
                                     {QStringLiteral("width"), 390}, {QStringLiteral("height"), 720}});
        engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
        QCOMPARE(engine.rootObjects().size(), 1);
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
        QVERIFY(window && QTest::qWaitForWindowExposed(window));
        const auto skip = [window] { return sceneItem(window->contentItem(), "skipFirstRunDownload"); };
        waitForLayers(window);
        QTRY_VERIFY(skip() && skip()->isVisible() && skip()->isEnabled());
        QVERIFY(!window->grabWindow().isNull());
        auto *touch = QTest::createTouchDevice();
        const auto point = sceneCenter(skip());
        QVERIFY(window->contentItem()->contains(point));
        QTest::touchEvent(window, touch).press(0, point, window);
        QTest::touchEvent(window, touch).release(0, point, window);
        QTRY_VERIFY(!window->property("firstRun").toBool());
        QSettings settings;
        settings.sync();
        QVERIFY(settings.value(QStringLiteral("firstRun/completed")).toBool());
    }
    {
        QSettings settings;
        settings.setValue(QStringLiteral("firstRun/completed"), false);
        settings.setValue(QStringLiteral("firstRun/stage"), QStringLiteral("maps"));
        settings.setValue(QStringLiteral("firstRun/nearby"), true);
        settings.setValue(QStringLiteral("firstRun/latitude"), 48.0);
        settings.setValue(QStringLiteral("firstRun/longitude"), 2.0);
        settings.sync();
        downloads.setRegions({});
        QQmlApplicationEngine engine;
        engine.setInitialProperties({{QStringLiteral("downloads"), QVariant::fromValue(&downloads)},
                                     {QStringLiteral("firstRun"), true},
                                     {QStringLiteral("width"), 390}, {QStringLiteral("height"), 720}});
        engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
        QCOMPARE(engine.rootObjects().size(), 1);
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
        QVERIFY(window && QTest::qWaitForWindowExposed(window));
        QTRY_VERIFY(window->property("firstRunNearbyFallback").toBool());
        QVERIFY(!window->property("firstRunNearby").toBool());
        settings.sync();
        QVERIFY(!settings.value(QStringLiteral("firstRun/nearby")).toBool());
        QVERIFY(settings.value(QStringLiteral("firstRun/nearbyPending")).toBool());
    }
    {
        QQmlApplicationEngine engine;
        engine.setInitialProperties({{QStringLiteral("downloads"), QVariant::fromValue(&downloads)},
                                     {QStringLiteral("firstRun"), true},
                                     {QStringLiteral("width"), 390}, {QStringLiteral("height"), 720}});
        engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
        QCOMPARE(engine.rootObjects().size(), 1);
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
        QVERIFY(window && QTest::qWaitForWindowExposed(window));
        QTRY_VERIFY(window->property("firstRunNearbyFallback").toBool());
        QSettings settings;
        settings.sync();
        QVERIFY(settings.value(QStringLiteral("firstRun/nearbyPending")).toBool());
        waitForLayers(window);
        auto *browse = sceneItem(window->contentItem(), "firstRunBrowseAll");
        QTRY_VERIFY(browse && browse->isVisible());
        auto *advisory = sceneItem(window->contentItem(), "regionBoundariesUnavailable");
        QTRY_VERIFY(advisory && advisory->isVisible());
        QVERIFY(advisory->property("text").toString().contains(regionsPath));
        revealControl(browse);
        auto *touch = QTest::createTouchDevice();
        const auto point = sceneCenter(browse);
        QTest::touchEvent(window, touch).press(0, point, window);
        QTest::touchEvent(window, touch).release(0, point, window);
        QTRY_VERIFY(!window->property("firstRunNearbyFallback").toBool());
        settings.sync();
        QVERIFY(!settings.value(QStringLiteral("firstRun/nearbyPending")).toBool());
        QVERIFY(advisory->isVisible());
        QVERIFY(!browse->isVisible());
    }
    if (!qEnvironmentVariableIsEmpty("OSMLIN_TEST_REGIONS")) {
        QSettings settings;
        settings.setValue(QStringLiteral("firstRun/completed"), false);
        settings.setValue(QStringLiteral("firstRun/stage"), QStringLiteral("maps"));
        settings.setValue(QStringLiteral("firstRun/nearby"), false);
        settings.setValue(QStringLiteral("firstRun/nearbyPending"), true);
        settings.setValue(QStringLiteral("firstRun/latitude"), -12.0);
        settings.setValue(QStringLiteral("firstRun/longitude"), 17.0);
        settings.sync();
        downloads.setRegionDownloadUrl(QUrl::fromLocalFile(qEnvironmentVariable("OSMLIN_TEST_REGIONS")));
        QQmlApplicationEngine engine;
        engine.setInitialProperties({{QStringLiteral("downloads"), QVariant::fromValue(&downloads)},
                                     {QStringLiteral("firstRun"), true},
                                     {QStringLiteral("width"), 390}, {QStringLiteral("height"), 720}});
        engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
        QCOMPARE(engine.rootObjects().size(), 1);
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
        QVERIFY(window && QTest::qWaitForWindowExposed(window));
        QTRY_VERIFY(window->property("firstRunNearbyFallback").toBool());
        waitForLayers(window);
        QVERIFY(!downloads.regionBoundariesAvailable());
        auto *button = sceneItem(window->contentItem(), "downloadRegionBoundaries");
        QTRY_VERIFY(button && button->isVisible());
        revealControl(button);
        auto *touch = QTest::createTouchDevice();
        const auto point = sceneCenter(button);
        QTest::touchEvent(window, touch).press(0, point, window);
        QTest::touchEvent(window, touch).release(0, point, window);
        QTRY_VERIFY_WITH_TIMEOUT(downloads.regionBoundariesAvailable(), 30000);
        QTRY_VERIFY(window->property("firstRunNearby").toBool());
        settings.sync();
        QVERIFY(!settings.value(QStringLiteral("firstRun/nearbyPending")).toBool());
        saveScreenshot(window, QStringLiteral("phone-nearby-pending-restored.png"));
    }
    resetFirstRunSettings();
}

void MapViewTest::firstRunLowSpaceRecovery()
{
    resetFirstRunSettings();
    QTemporaryDir directory;
    const auto index = directory.filePath("index.gz");
    QVERIFY(MapDownloadFixtures::writeFile(index, MapDownloadFixtures::archiveBytes(
        "index.xml", "<osmand_regions><region type=\"map\" name=\"New_region_2.obf.zip\" "
        "containerSize=\"1000000\"/></osmand_regions>", true)));
    MapDownloads downloads(directory.path(), QUrl::fromLocalFile(index));
    downloads.setAvailableSpaceProvider([](const QString &) { return qint64(0); });
    QSettings settings(directory.filePath("storage.ini"), QSettings::IniFormat);
    StorageLocation storage(settings, directory.path());
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("downloads"), QVariant::fromValue(&downloads)},
                                 {QStringLiteral("storageLocation"), QVariant::fromValue(&storage)},
                                 {QStringLiteral("firstRun"), true},
                                 {QStringLiteral("width"), 390}, {QStringLiteral("height"), 720}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window && QTest::qWaitForWindowExposed(window));
    auto *touch = QTest::createTouchDevice();
    const auto tap = [&](QQuickItem *item) {
        const auto point = sceneCenter(item);
        QTest::touchEvent(window, touch).press(0, point, window);
        QTest::touchEvent(window, touch).release(0, point, window);
    };
    const auto manual = [window] { return sceneItem(window->contentItem(), "firstRunManual"); };
    QTRY_VERIFY(manual() && manual()->isVisible());
    tap(manual());
    waitForLayers(window);
    QTRY_COMPARE(downloads.rowCount(), 1);
    downloads.download("New_region_2.obf.zip");
    QTRY_VERIFY(!downloads.error().isEmpty());
    QVERIFY(downloads.error().contains(QStringLiteral("space"), Qt::CaseInsensitive));
    QVERIFY(window->property("firstRun").toBool());
    const auto storageButton = [window] { return sceneItem(window->contentItem(), "firstRunMapsStorage"); };
    QTRY_VERIFY(storageButton() && storageButton()->isVisible() && storageButton()->isEnabled());
    QVERIFY(!window->grabWindow().isNull());
    revealControl(storageButton());
    QVERIFY(!window->grabWindow().isNull());
    QVERIFY(window->contentItem()->contains(sceneCenter(storageButton())));
    tap(storageButton());
    QTRY_VERIFY(window->findChild<QObject *>("storageLocationPage"));
    QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject *>("storageLocationPage"), "closeRequested"));
    QTRY_VERIFY(storageButton() && storageButton()->isVisible());
}

void MapViewTest::storageSettingsRestartWithTouch()
{
    resetFirstRunSettings();
    QTemporaryDir directory;
    QVERIFY(QDir().mkpath(directory.filePath("data")));
    const auto destination = directory.filePath(QStringLiteral("destination #1 % bad"));
    QVERIFY(QDir().mkpath(destination));
    QVERIFY(QDir().mkpath(directory.filePath("stale-child")));
    QSettings settings(directory.filePath("storage.ini"), QSettings::IniFormat);
    StorageLocation storage(settings, directory.filePath("data"));
    MapDownloads downloads(directory.filePath("data/maps"), QUrl::fromLocalFile(directory.filePath("missing")));
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("downloads"), QVariant::fromValue(&downloads)},
                                 {QStringLiteral("storageLocation"), QVariant::fromValue(&storage)},
                                 {QStringLiteral("firstRun"), true},
                                 {QStringLiteral("width"), 390}, {QStringLiteral("height"), 720}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    if (window)
        window->showMaximized();
    QVERIFY(window && QTest::qWaitForWindowExposed(window));
    auto *touch = QTest::createTouchDevice();
    const auto tap = [&](QQuickItem *item) {
        const auto point = sceneCenter(item);
        QVERIFY(QRect(QPoint(0, 0), window->size()).contains(point));
        QTest::touchEvent(window, touch).press(0, point, window);
        QTest::touchEvent(window, touch).release(0, point, window);
    };
    const auto manual = [window] { return sceneItem(window->contentItem(), "firstRunManual"); };
    QTRY_VERIFY(manual() && manual()->isVisible());
    tap(manual());
    waitForLayers(window);
    const auto storageButton = [window] { return sceneItem(window->contentItem(), "firstRunMapsStorage"); };
    QTRY_VERIFY(storageButton() && storageButton()->isVisible());
    revealControl(storageButton());
    tap(storageButton());
    QTRY_VERIFY(window->findChild<QObject *>("storageLocationPage"));
    waitForLayers(window);
    auto *dataCapacity = sceneItem(window->contentItem(), "storageDataCapacity");
    QTRY_VERIFY(dataCapacity && dataCapacity->isVisible());
    QCOMPARE(dataCapacity->property("text").toString(), storage.pathSpaceDescription(storage.dataPath()));
    QVERIFY(!storage.schedule(QUrl::fromLocalFile(directory.filePath("missing")), false));
    auto *storageError = sceneItem(window->contentItem(), "storageSettingsError");
    QTRY_VERIFY(storageError && storageError->isVisible());
    auto *accessibleError = QAccessible::queryAccessibleInterface(storageError);
    QVERIFY(accessibleError);
    QCOMPARE(accessibleError->role(), QAccessible::AlertMessage);
    QCOMPARE(accessibleError->text(QAccessible::Name), storage.error());
    const auto choose = [window] { return sceneItem(window->contentItem(), "chooseDataLocation"); };
    QTRY_VERIFY(choose() && choose()->isVisible());
    revealControl(choose());
    tap(choose());
    auto *chooser = window->findChild<QObject *>("storageFolderChooser");
    QTRY_VERIFY(chooser && chooser->property("visible").toBool());
    const auto pathField = [window] { return sceneItem(window->contentItem(), "storageFolderPath"); };
    QTRY_VERIFY(pathField() && pathField()->isVisible());
    tap(pathField());
    QTRY_VERIFY(pathField()->hasActiveFocus());
    const auto enterPath = [&](const QString &path) {
        tap(pathField());
        QTRY_VERIFY(pathField()->hasActiveFocus());
        QTest::keyClick(window, Qt::Key_A, Qt::ControlModifier);
        QInputMethodEvent input;
        input.setCommitString(path);
        QCoreApplication::sendEvent(pathField(), &input);
        QCOMPARE(pathField()->property("text").toString(), path);
    };
    enterPath(directory.filePath("missing"));
    const auto openPath = [window] { return sceneItem(window->contentItem(), "storageFolderOpenPath"); };
    QTRY_VERIFY(openPath() && openPath()->isEnabled());
    tap(openPath());
    const auto pathError = [window] { return sceneItem(window->contentItem(), "storageFolderPathError"); };
    QTRY_VERIFY(pathError() && pathError()->isVisible());
    auto *accessiblePathError = QAccessible::queryAccessibleInterface(pathError());
    QVERIFY(accessiblePathError);
    QCOMPARE(accessiblePathError->role(), QAccessible::AlertMessage);
    QCOMPARE(accessiblePathError->text(QAccessible::Name),
             pathError()->property("text").toString());
    const auto selectFolder = [window] { return sceneItem(window->contentItem(), "storageFolderSelect"); };
    QTRY_VERIFY(selectFolder() && !selectFolder()->isEnabled());
    QVERIFY(!storage.pending());
    enterPath(destination);
    QTest::keyClick(window, Qt::Key_Return);
    auto *parentButton = sceneItem(window->contentItem(), "storageFolderUp");
    QVERIFY(parentButton);
    QVERIFY(QMetaObject::invokeMethod(parentButton, "clicked"));
    QCOMPARE(chooser->property("selectedFolder").toUrl(), QUrl::fromLocalFile(directory.path()));
    QVariant childResult;
    QVERIFY(QMetaObject::invokeMethod(chooser, "navigateChild", Q_RETURN_ARG(QVariant, childResult),
                                     Q_ARG(QVariant, QVariant::fromValue(QUrl::fromLocalFile(destination)))));
    QVERIFY(childResult.toBool());
    QVERIFY(QMetaObject::invokeMethod(chooser, "navigateChild", Q_RETURN_ARG(QVariant, childResult),
                                     Q_ARG(QVariant, QVariant::fromValue(QUrl::fromLocalFile(directory.filePath("stale-child"))))));
    QVERIFY(!childResult.toBool());
    QCOMPARE(chooser->property("selectedFolder").toUrl(), QUrl::fromLocalFile(destination));
    QVERIFY(QMetaObject::invokeMethod(chooser, "navigateTo", Q_RETURN_ARG(QVariant, childResult),
                                     Q_ARG(QVariant, QVariant::fromValue(QUrl::fromLocalFile(directory.filePath("missing"))))));
    QVERIFY(!childResult.toBool());
    QCOMPARE(chooser->property("selectedFolder").toUrl(), QUrl::fromLocalFile(destination));
    QVERIFY(QMetaObject::invokeMethod(chooser, "initialize",
                                     Q_ARG(QVariant, QVariant::fromValue(QUrl::fromLocalFile(directory.filePath("missing"))))));
    QVERIFY(chooser->property("selectedFolder").toUrl().isEmpty());
    QVERIFY(!selectFolder()->isEnabled());
    QVERIFY(pathError()->isVisible());
    enterPath(destination);
    QTest::keyClick(window, Qt::Key_Return);
    QTRY_VERIFY(!pathError()->isVisible());
    QTRY_VERIFY(selectFolder()->isVisible() && selectFolder()->isEnabled());
    auto *folderModel = window->findChild<QObject *>("storageFolderModel");
    QVERIFY(folderModel);
    QTRY_COMPARE(folderModel->property("folder").toUrl(), QUrl::fromLocalFile(destination));
    auto *currentFolder = sceneItem(window->contentItem(), "storageFolderCurrent");
    QTRY_VERIFY(currentFolder);
    QTRY_COMPARE(currentFolder->property("text").toString(), destination);
    auto *folderCapacity = sceneItem(window->contentItem(), "storageFolderCapacity");
    QTRY_VERIFY(folderCapacity && folderCapacity->isVisible());
    QTRY_COMPARE(folderCapacity->property("text").toString(), storage.pathSpaceDescription(destination));
    saveScreenshot(window, QStringLiteral("storage-folder-chooser.png"));
    tap(selectFolder());
    QTRY_VERIFY(storage.pending());
    QVERIFY(storage.error().isEmpty());
    QVERIFY(!storageError->isVisible());
    QCOMPARE(settings.value(QStringLiteral("storage/pendingParent")).toString(), destination);
    const auto start = [window] { return sceneItem(window->contentItem(), "startStorageMigration"); };
    QTRY_VERIFY(start() && start()->isVisible());
    revealControl(start());
    saveScreenshot(window, QStringLiteral("storage-settings-pending.png"));
    tap(start());
    auto *dialog = window->findChild<QObject *>("storageRestartConfirmation");
    QTRY_VERIFY(dialog && dialog->property("visible").toBool());
    QVERIFY(QMetaObject::invokeMethod(dialog, "reject"));
    QTRY_VERIFY(!dialog->property("visible").toBool());
    QVERIFY(storage.pending());
    const auto cancel = [window] { return sceneItem(window->contentItem(), "cancelScheduledStorage"); };
    QTRY_VERIFY(cancel() && cancel()->isVisible());
    revealControl(cancel());
    tap(cancel());
    QTRY_VERIFY(!storage.pending());
}

void MapViewTest::migratedStorageReopensLibraries()
{
    using namespace MapDownloadFixtures;
    const auto reopenRoot = qEnvironmentVariable("OSMLIN_STORAGE_REOPEN_FIXTURE");
    if (!reopenRoot.isEmpty()) {
        QSettings reopened(reopenRoot + "/storage.ini", QSettings::IniFormat);
        StorageLocation storage(reopened, reopenRoot + "/data");
        QVERIFY(storage.available());
        QVERIFY(storage.dataPath() != reopenRoot + "/data");
        QCOMPARE(reopened.value(QStringLiteral("map/files")).toStringList(),
                 QStringList{storage.dataPath() + "/maps/fixture.obf"});
        MapDownloads maps(storage.dataPath() + "/maps");
        const auto installed = maps.installedMaps();
        QCOMPARE(installed.size(), 1);
        QQuickWindow window;
        window.resize(390, 720);
        MapView map(window.contentItem());
        map.setSize(window.size());
        MapSession session(map, reopened);
        session.restore(installed);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        QTRY_COMPARE(map.openedMaps(), installed);
        Favorites favorites(storage.dataPath() + "/favorites/favorites.gpx");
        QCOMPARE(favorites.rowCount(), 1);
        const auto place = favorites.favoriteDetails(0);
        QCOMPARE(place.value("name").toString(), QStringLiteral("Saved place"));
        QCOMPARE(place.value("group").toString(), QStringLiteral("Trips"));
        QCOMPARE(place.value("location").toPointF(), QPointF(2, 48));
        Tracks tracks(storage.dataPath() + "/tracks");
        QCOMPARE(tracks.rowCount(), 1);
        QVERIFY(tracks.isShown(0) || tracks.setShown(0, true));
        const auto segments = tracks.visibleSegments();
        QCOMPARE(segments.size(), 1);
        QCOMPARE(segments.first().points, (QList<QPointF>{{2, 48}, {2.1, 48.1}}));
        PluginPackages plugins(storage.dataPath() + "/plugin-packages");
        QCOMPARE(plugins.packages().size(), 1);
        map.setMapStyleDirectory(storage.dataPath() + "/rendering");
        plugins.restoreEnabledStyles(map, reopened);
        QVERIFY2(plugins.error().isEmpty(), qPrintable(plugins.error()));
        QVERIFY(map.setMapAppearance(QStringLiteral("storage_style"), 100, 100));
        return;
    }
    QTemporaryDir directory;
    const QDir root(directory.path());
    QVERIFY(root.mkpath("data/maps"));
    QVERIFY(root.mkpath("destination"));
    const QString data = root.filePath("data");
    const QString settingsPath = root.filePath("storage.ini");
    QVERIFY(QFile::copy(testMap().toLocalFile(), data + "/maps/fixture.obf"));
    const auto sourceGpx = root.filePath("source.gpx");
    QVERIFY(writeFile(sourceGpx, QByteArrayLiteral(
        "<?xml version=\"1.0\"?><gpx version=\"1.1\" creator=\"test\" "
        "xmlns=\"http://www.topografix.com/GPX/1/1\"><trk><name>Test track</name>"
        "<trkseg><trkpt lat=\"48\" lon=\"2\"/><trkpt lat=\"48.1\" lon=\"2.1\"/>"
        "</trkseg></trk></gpx>")));
    const auto package = root.filePath("plugin.osf");
    QVERIFY(writeFile(package, archiveBytes({
        {"items.json", R"({"version":3,"items":[{"type":"PLUGIN","pluginId":"example.storage","name":{"":"Storage plugin"}},{"type":"FILE","pluginId":"example.storage","subtype":"rendering_style","file":"rendering/storage_style.render.xml"}]})"},
        {"rendering/storage_style.render.xml", R"(<renderingStyle name="Storage style" depends="default"/>)"}
    })));
    {
        Favorites favorites(data + "/favorites/favorites.gpx");
        QVERIFY(favorites.add("Saved place", "Trips", {2, 48}));
        Tracks tracks(data + "/tracks");
        QVERIFY(tracks.importGpx(QUrl::fromLocalFile(sourceGpx)));
        PluginPackages plugins(data + "/plugin-packages");
        MapView map;
        map.setMapStyleDirectory(data + "/rendering");
        QSettings settings(settingsPath, QSettings::IniFormat);
        plugins.restoreEnabledStyles(map, settings);
        QVERIFY2(plugins.importPackage(QUrl::fromLocalFile(package)), qPrintable(plugins.error()));
        QVERIFY2(plugins.setStylePluginEnabled(QStringLiteral("example.storage"), true), qPrintable(plugins.error()));
        settings.sync();
    }
    {
        QSettings settings(settingsPath, QSettings::IniFormat);
        settings.setValue(QStringLiteral("map/files"), QStringList{data + "/maps/fixture.obf"});
        settings.setValue(QStringLiteral("map/center"), QPointF(24.16, 56.93));
        settings.setValue(QStringLiteral("map/zoom"), 14);
        StorageLocation storage(settings, data);
        QVERIFY(storage.schedule(QUrl::fromLocalFile(root.filePath("destination")), false));
        QVERIFY2(storage.migrate(), qPrintable(storage.error()));
    }
    // A reference back to the original library must not satisfy the reopen checks.
    QVERIFY(QDir(root).rename("data", "unmounted"));
    QVERIFY(!root.exists("data"));
    QProcess child;
    auto environment = QProcessEnvironment::systemEnvironment();
    environment.insert(QStringLiteral("OSMLIN_STORAGE_REOPEN_FIXTURE"), root.path());
    child.setProcessEnvironment(environment);
    child.start(QCoreApplication::applicationFilePath(), {QStringLiteral("migratedStorageReopensLibraries")});
    QVERIFY(child.waitForStarted());
    QVERIFY2(child.waitForFinished(60000), qPrintable(child.errorString()));
    QCOMPARE(child.exitStatus(), QProcess::NormalExit);
    QVERIFY2(child.exitCode() == 0, child.readAllStandardOutput().constData());
}

void MapViewTest::firstRunManualAndOfflineFailure()
{
    resetFirstRunSettings();
    QTemporaryDir directory;
    MapDownloads downloads(directory.path(), QUrl::fromLocalFile(directory.filePath(QStringLiteral("missing.gz"))));
    auto *source = new TestPositionSource;
    MapLocation location(source);
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("downloads"), QVariant::fromValue(&downloads)},
                                 {QStringLiteral("location"), QVariant::fromValue(&location)},
                                 {QStringLiteral("firstRun"), true},
                                 {QStringLiteral("width"), 390}, {QStringLiteral("height"), 720}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window && QTest::qWaitForWindowExposed(window));
    const auto manual = [window] { return sceneItem(window->contentItem(), QStringLiteral("firstRunManual")); };
    QTRY_VERIFY(manual() && manual()->isVisible());
    auto *touch = QTest::createTouchDevice();
    const auto tap = [&](QQuickItem *item) {
        const auto point = sceneCenter(item);
        QTest::touchEvent(window, touch).press(0, point, window);
        QTest::touchEvent(window, touch).release(0, point, window);
    };
    auto *locate = sceneItem(window->contentItem(), "firstRunLocation");
    QVERIFY(locate && QMetaObject::invokeMethod(locate, "clicked"));
    QVERIFY(window->property("firstRunLocating").toBool());
    tap(manual());
    QVERIFY(!window->property("firstRunLocating").toBool());
    source->report(QPointF(2.0, 48.0), 1);
    QVERIFY(!window->property("firstRunNearby").toBool());
    QTRY_VERIFY(!downloads.error().isEmpty());
    auto *back = window->findChild<QObject *>(QStringLiteral("closeOfflineMapsAction"));
    QVERIFY(back && QMetaObject::invokeMethod(back, "trigger"));
    QTRY_VERIFY(manual() && manual()->isVisible());
    auto *skip = sceneItem(window->contentItem(), QStringLiteral("firstRunSkip"));
    QVERIFY(skip && skip->isVisible());
    tap(skip);
    QTRY_VERIFY(!window->property("firstRun").toBool());
}

void MapViewTest::firstRunSkip()
{
    resetFirstRunSettings();
    QTemporaryDir directory;
    MapDownloads downloads(directory.path(), QUrl::fromLocalFile(directory.filePath(QStringLiteral("missing.gz"))));
    auto *source = new TestPositionSource;
    MapLocation location(source);
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("downloads"), QVariant::fromValue(&downloads)},
                                 {QStringLiteral("location"), QVariant::fromValue(&location)},
                                 {QStringLiteral("firstRun"), true},
                                 {QStringLiteral("width"), 390}, {QStringLiteral("height"), 720}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window && QTest::qWaitForWindowExposed(window));
    const auto skip = [window] { return sceneItem(window->contentItem(), QStringLiteral("firstRunSkip")); };
    QTRY_VERIFY(skip() && skip()->isVisible());
    auto *touch = QTest::createTouchDevice();
    auto *locate = sceneItem(window->contentItem(), "firstRunLocation");
    QVERIFY(locate && QMetaObject::invokeMethod(locate, "clicked"));
    QVERIFY(window->property("firstRunLocating").toBool());
    const auto point = sceneCenter(skip());
    QTest::touchEvent(window, touch).press(0, point, window);
    QTest::touchEvent(window, touch).release(0, point, window);
    QTRY_VERIFY(!window->property("firstRun").toBool());
    QVERIFY(!window->property("firstRunLocating").toBool());
    source->report(QPointF(2.0, 48.0), 1);
    QVERIFY(!window->property("firstRun").toBool());
    QVERIFY(!sceneItem(window->contentItem(), "skipFirstRunDownload"));
    QVERIFY(downloads.activity().isEmpty());
    QVERIFY(downloads.error().isEmpty());
}

void MapViewTest::firstRunIgnoresNonStandardMapInstalls()
{
    resetFirstRunSettings();
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    MapDownloads downloads(directory.path(), QUrl::fromLocalFile(directory.filePath("missing.gz")));
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("downloads"), QVariant::fromValue(&downloads)},
                                 {QStringLiteral("firstRun"), true},
                                 {QStringLiteral("width"), 390}, {QStringLiteral("height"), 720}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window && QTest::qWaitForWindowExposed(window));
    for (const auto *name : {"area.road.obf", "area.wiki.obf", "area.srtm.obf",
                             "area.depth.obf", "area.travel.obf", "other.gpx"}) {
        emit downloads.mapInstalled(QUrl::fromLocalFile(directory.filePath(QLatin1String(name))));
        QVERIFY(window->property("firstRun").toBool());
    }
    emit downloads.mapInstalled(QUrl(QStringLiteral("https://example.invalid/area.obf")));
    QVERIFY(window->property("firstRun").toBool());
    emit downloads.mapInstalled(QUrl::fromLocalFile(directory.filePath(QStringLiteral("area.OBF"))));
    QVERIFY(!window->property("firstRun").toBool());
    resetFirstRunSettings();
}

void MapViewTest::firstRunOpensInstalledMap()
{
    resetFirstRunSettings();
    QTemporaryDir directory;
    QVERIFY(QFile::copy(testMap().toLocalFile(), directory.filePath("Initial.obf")));
    QVERIFY(MapDownloadFixtures::writeFile(directory.filePath("Fixture.otf"), "font"));
    MapDownloads downloads(directory.path(), QUrl::fromLocalFile(directory.filePath("missing.gz")));
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("downloads"), QVariant::fromValue(&downloads)},
                                 {QStringLiteral("firstRun"), true},
                                 {QStringLiteral("width"), 390}, {QStringLiteral("height"), 720}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window && QTest::qWaitForWindowExposed(window));
    const auto manual = [window] { return sceneItem(window->contentItem(), "firstRunManual"); };
    QTRY_VERIFY(manual() && manual()->isVisible());
    auto *touch = QTest::createTouchDevice();
    const auto tap = [&](QQuickItem *item) {
        const auto point = sceneCenter(item);
        QTest::touchEvent(window, touch).press(0, point, window);
        QTest::touchEvent(window, touch).release(0, point, window);
    };
    tap(manual());
    waitForLayers(window);
    auto *setup = window->findChild<QObject *>(QStringLiteral("firstRunDialog"));
    QVERIFY(setup);
    QTRY_VERIFY(!setup->property("visible").toBool());
    const auto localTab = [window] { return sceneItem(window->contentItem(), "localMapsTab"); };
    QTRY_VERIFY(localTab() && localTab()->isVisible() && localTab()->isEnabled());
    QVERIFY(!window->grabWindow().isNull());
    tap(localTab());
    QTRY_COMPARE(downloads.view(), MapDownloads::LocalMaps);
    const auto visibleFontTitle = [window] {
        const auto find = [](const auto &self, QQuickItem *item) -> bool {
            if (item->objectName() == QLatin1String("offlineMapTitle") && item->isVisible()
                && item->property("text").toString().contains(QLatin1String("Fixture")))
                return true;
            for (auto *child : item->childItems())
                if (self(self, child))
                    return true;
            return false;
        };
        return find(find, window->contentItem());
    };
    QTRY_VERIFY(visibleFontTitle());
    const auto openMap = [window] { return sceneItem(window->contentItem(), "openFirstRunLocalMap"); };
    QTRY_VERIFY(openMap() && openMap()->isVisible() && openMap()->isEnabled());
    revealControl(openMap());
    QVERIFY(!window->grabWindow().isNull());
    QVERIFY(window->contentItem()->contains(sceneCenter(openMap())));
    tap(openMap());
    QTRY_VERIFY(!window->property("firstRun").toBool());
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    QTRY_VERIFY(map->mapAvailable());
}

void MapViewTest::togglesDownloadedMapBoundariesWithTouch()
{
    if (qEnvironmentVariableIsEmpty("OSMLIN_REGIONS_FILE"))
        QSKIP("Set OSMLIN_REGIONS_FILE to the upstream regions.ocbf fixture");

    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QVERIFY(MapDownloadFixtures::writeFile(
        directory.filePath(QStringLiteral("France_ile-de-france_europe.obf")), "fixture"));
    MapDownloads downloads(directory.path());
    QVERIFY(!downloads.downloadedRegions().isEmpty());

    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window && QTest::qWaitForWindowExposed(window));
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    map->restoreMaps({testMap()}, {2.35, 48.86}, 7);
    map->setMapDownloads(&downloads);
    QVERIFY(map->downloadedRegionsAvailable());
    QVERIFY(map->showDownloadedRegions());
    QTRY_VERIFY(map->mapAvailable() && !map->mapsLoading());
    QTRY_COMPARE(map->zoom(), 7.0f);
    QTRY_VERIFY(qAbs(map->center().x() - 2.35) < 0.01);
    waitForLayers(window);
    map->setShowDownloadedRegions(false);
    window->grabWindow();
    const auto withoutBoundaries = mapImage(window);
    QVERIFY(!withoutBoundaries.isNull());
    map->setShowDownloadedRegions(true);
    QTRY_VERIFY(mapImage(window) != withoutBoundaries);
    saveScreenshot(window, QStringLiteral("phone-downloaded-map-boundaries.png"));

    auto *configure = window->findChild<QObject *>(QStringLiteral("configureMapAction"));
    QVERIFY(configure && QMetaObject::invokeMethod(configure, "trigger"));
    waitForLayers(window);
    const auto list = [&] {
        return sceneItem(window->contentItem(), QStringLiteral("mapConfigurationList"));
    };
    QTRY_VERIFY(list());
    const auto entries = list()->property("model").toList();
    int index = 0;
    while (index < entries.size()
        && !entries.at(index).toMap().value(QStringLiteral("downloadedRegions")).toBool())
        ++index;
    QVERIFY(index < entries.size());
    QVERIFY(QMetaObject::invokeMethod(list(), "positionViewAtIndex",
        Q_ARG(int, index), Q_ARG(int, 2))); // ListView.Center
    window->grabWindow();
    const auto toggle = [&] {
        return sceneItem(window->contentItem(), QStringLiteral("showDownloadedRegions"));
    };
    QTRY_VERIFY(toggle() && toggle()->isVisible() && toggle()->isEnabled());
    QVERIFY(toggle()->property("checked").toBool());
    const auto position = sceneCenter(toggle());
    QVERIFY(QRect(QPoint(), window->size()).contains(position));
    auto *touch = QTest::createTouchDevice();
    QTest::touchEvent(window, touch).press(0, position, window);
    QTest::touchEvent(window, touch).release(0, position, window);
    QTRY_VERIFY(!map->showDownloadedRegions());
    QTRY_VERIFY(toggle() && !toggle()->property("checked").toBool());
    QTest::touchEvent(window, touch).press(0, sceneCenter(toggle()), window);
    QTest::touchEvent(window, touch).release(0, sceneCenter(toggle()), window);
    QTRY_VERIFY(map->showDownloadedRegions());
}

void MapViewTest::opensDrawerUpdateCountWithTouch()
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
    engine.setInitialProperties({{QStringLiteral("downloads"), QVariant::fromValue(&downloads)},
                                 {QStringLiteral("width"), 390}, {QStringLiteral("height"), 720}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window && QTest::qWaitForWindowActive(window));
    auto *touch = QTest::createTouchDevice();
    const auto tap = [&](QQuickItem *item) {
        const auto position = sceneCenter(item);
        QTest::touchEvent(window, touch).press(0, position, window);
        QTest::touchEvent(window, touch).release(0, position, window);
    };
    auto *menu = sceneItem(window->contentItem(), QStringLiteral("compactMapMenu"));
    QVERIFY(menu && menu->isVisible());
    tap(menu);
    auto *drawer = window->findChild<QObject *>(QStringLiteral("mainDrawer"));
    QVERIFY(drawer);
    QTRY_VERIFY(drawer->property("opened").toBool());
    auto *row = sceneItem(window->contentItem(), QStringLiteral("compactDrawerAction-offlineMapsAction"));
    QVERIFY(row && row->isVisible());
    QCOMPARE(row->property("text").toString(), QStringLiteral("Offline maps"));
    saveScreenshot(window, QStringLiteral("phone-drawer-before-catalog.png"));

    tap(row);
    waitForLayers(window);
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("offlineMapType")));
    QTRY_COMPARE(downloads.drawerUpdateCount(), 1);
    auto *back = window->findChild<QObject *>(QStringLiteral("closeOfflineMapsAction"));
    QVERIFY(back && QMetaObject::invokeMethod(back, "trigger"));
    waitForLayers(window);
    QTRY_VERIFY(menu->isVisible() && !drawer->property("opened").toBool());
    tap(menu);
    QTRY_VERIFY(drawer->property("opened").toBool());
    row = sceneItem(window->contentItem(), QStringLiteral("compactDrawerAction-offlineMapsAction"));
    QVERIFY(row && row->isVisible());
    QCOMPARE(row->property("text").toString(), QStringLiteral("Offline maps (1)"));
    saveScreenshot(window, QStringLiteral("phone-drawer-offline-count.png"));
    tap(row);
    waitForLayers(window);
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("offlineMapType")));
}

void MapViewTest::navigatesDownloadRegionsOnPhone()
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
    engine.setInitialProperties({{QStringLiteral("downloads"), QVariant::fromValue(&downloads)},
                                 {QStringLiteral("width"), 390}, {QStringLiteral("height"), 720}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window);
    QVERIFY(QTest::qWaitForWindowExposed(window));
    auto *action = window->findChild<QObject *>(QStringLiteral("offlineMapsAction"));
    QVERIFY(action);
    QVERIFY(QMetaObject::invokeMethod(action, "trigger"));
    waitForLayers(window);
    auto *touch = QTest::createTouchDevice();
    const auto tap = [&](QQuickItem *item) {
        const auto position = sceneCenter(item);
        QTest::touchEvent(window, touch).press(0, position, window);
        QTest::touchEvent(window, touch).release(0, position, window);
    };
    const auto row = [window] { return sceneItem(window->contentItem(), QStringLiteral("offlineMapRow")); };
    const auto storage = [window] { return sceneItem(window->contentItem(), QStringLiteral("offlineStorageSummary")); };
    QTRY_VERIFY(storage() && storage()->isVisible());
    const auto *available = sceneItem(window->contentItem(), QStringLiteral("offlineStorageAvailable"));
    QVERIFY(available && available->property("text").toString().startsWith(QStringLiteral("Free ")));
    const auto *usage = sceneItem(window->contentItem(), QStringLiteral("offlineStorageUsage"));
    QVERIFY(usage && usage->isVisible());
    saveScreenshot(window, QStringLiteral("phone-offline-storage-downloads.png"));
    QTRY_VERIFY(row() && row()->isVisible());
    tap(row());
    QTRY_COMPARE(downloads.regionTitle(), QStringLiteral("Europe"));
    QTRY_VERIFY(row() && row()->isVisible());
    tap(row());
    QTRY_COMPARE(downloads.regionTitle(), QStringLiteral("France"));
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("offlineMapDetailsButton")));
    saveScreenshot(window, QStringLiteral("phone-offline-regions.png"));
    auto *back = sceneItem(window->contentItem(), QStringLiteral("offlineRegionBack"));
    QVERIFY(back && back->isVisible());
    tap(back);
    QTRY_COMPARE(downloads.regionTitle(), QStringLiteral("Europe"));

    const auto local = [window] { return sceneItem(window->contentItem(), QStringLiteral("localMapsTab")); };
    QTRY_VERIFY(local() && local()->isVisible());
    tap(local());
    QTRY_COMPARE(downloads.view(), MapDownloads::LocalMaps);
    QTRY_VERIFY(storage() && !storage()->isVisible());
    const auto updates = [window] { return sceneItem(window->contentItem(), QStringLiteral("mapUpdatesTab")); };
    QTRY_VERIFY(updates() && updates()->isVisible());
    tap(updates());
    QTRY_COMPARE(downloads.view(), MapDownloads::Updates);
    QTRY_VERIFY(storage() && storage()->isVisible());
    saveScreenshot(window, QStringLiteral("phone-offline-storage-updates.png"));
}

void MapViewTest::confirmsActiveDownloadCancellationOnPhone()
{
    QTcpServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    QTcpSocket *request = nullptr;
    connect(&server, &QTcpServer::newConnection, &server, [&] {
        request = server.nextPendingConnection();
        connect(request, &QTcpSocket::readyRead, request, [request] {
            request->readAll();
            request->write("HTTP/1.1 200 OK\r\nContent-Length: 1000000\r\nConnection: keep-alive\r\n\r\n");
            request->flush();
        });
    });

    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto catalogPath = directory.filePath(QStringLiteral("index.gz"));
    QVERIFY(MapDownloadFixtures::writeFile(catalogPath, MapDownloadFixtures::archiveBytes(
        "index.xml", "<osmand_regions><region type=\"map\" name=\"New_region_2.obf.zip\" "
        "containerSize=\"1000000\"/><wiki type=\"wikimap\" name=\"New_region_2.wiki.obf.zip\" "
        "containerSize=\"1000000\"/></osmand_regions>", true)));
    const QUrl endpoint(QStringLiteral("http://127.0.0.1:%1").arg(server.serverPort()));
    MapDownloads downloads(directory.path(), QUrl::fromLocalFile(catalogPath), endpoint);
    downloads.refresh();
    QTRY_COMPARE(downloads.rowCount(), 1);
    downloads.download(QStringLiteral("New_region_2.obf.zip"));
    QTRY_VERIFY(downloads.canCancel());
    QQmlApplicationEngine engine;
    QQmlComponent notifications(&engine);
    notifications.setData(R"(
        import QtQml
        QtObject {
            signal available()
            signal unavailable(string message)
            signal action(string operation, string actionName)
            function update(operation, title, text, actions, progress) {
                if (operation === "download")
                    available()
            }
            function remove(operation) {}
            function showResult(title, text) {}
        }
    )", QUrl());
    std::unique_ptr<QObject> notificationFixture(notifications.create());
    QVERIFY2(notificationFixture, qPrintable(notifications.errorString()));
    engine.setInitialProperties({{QStringLiteral("downloads"), QVariant::fromValue(&downloads)},
                                 {QStringLiteral("backgroundNotifications"), QVariant::fromValue(notificationFixture.get())},
                                 {QStringLiteral("width"), 390}, {QStringLiteral("height"), 720}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window);
    QVERIFY(QTest::qWaitForWindowExposed(window));
    QTRY_VERIFY(request);

    auto *touch = QTest::createTouchDevice();
    const auto tap = [window, touch](QQuickItem *item) {
        const auto position = sceneCenter(item);
        QTest::touchEvent(window, touch).press(0, position, window);
        QTest::touchEvent(window, touch).release(0, position, window);
    };
    QVERIFY(QMetaObject::invokeMethod(window, "updateBackgroundNotifications"));
    window->close();
    const auto keepRunning = [window] {
        return sceneItem(window->contentItem(), QStringLiteral("keepRunningInBackground"));
    };
    QTRY_VERIFY(keepRunning() && keepRunning()->isVisible() && keepRunning()->isEnabled());
    window->grabWindow();
    tap(keepRunning());
    QTRY_VERIFY(!window->isVisible());
    QVERIFY(downloads.canCancel());
    QVERIFY(QMetaObject::invokeMethod(notificationFixture.get(), "action",
                                     Q_ARG(QString, QStringLiteral("download")),
                                     Q_ARG(QString, QStringLiteral("default"))));
    QVERIFY(QTest::qWaitForWindowExposed(window));
    waitForLayers(window);

    const auto cancel = [&] { return sceneItem(window->contentItem(), QStringLiteral("cancelDownloadButton")); };
    QTRY_VERIFY(cancel() && cancel()->isVisible());
    const auto storage = [window] { return sceneItem(window->contentItem(), QStringLiteral("offlineStorageSummary")); };
    QVERIFY(storage() && !storage()->isVisible());
    auto *cancelAccessible = QAccessible::queryAccessibleInterface(cancel());
    QVERIFY(cancelAccessible);
    QCOMPARE(cancelAccessible->text(QAccessible::Name), QStringLiteral("Cancel download"));
    auto *progress = sceneItem(window->contentItem(), QStringLiteral("mapDownloadProgress"));
    QVERIFY(progress && progress->isVisible());
    auto *progressAccessible = QAccessible::queryAccessibleInterface(progress);
    QVERIFY(progressAccessible);
    QCOMPARE(progressAccessible->text(QAccessible::Name), downloads.activity());
    tap(cancel());
    auto *dialog = window->findChild<QObject *>(QStringLiteral("confirmCancelDownloadDialog"));
    QVERIFY(dialog);
    QTRY_VERIFY(dialog->property("opened").toBool());
    QTest::keyClick(window, Qt::Key_Escape);
    QTRY_VERIFY(!dialog->property("visible").toBool());
    QVERIFY(downloads.canCancel());

    tap(cancel());
    QTRY_VERIFY(dialog->property("opened").toBool());
    tap(sceneItem(window->contentItem(), QStringLiteral("keepDownloadButton")));
    QTRY_VERIFY(!dialog->property("visible").toBool());
    QVERIFY(downloads.canCancel());

    tap(cancel());
    QTRY_VERIFY(dialog->property("opened").toBool());
    tap(sceneItem(window->contentItem(), QStringLiteral("confirmCancelDownloadButton")));
    QTRY_VERIFY(downloads.activity().isEmpty());
    QTRY_VERIFY(storage() && storage()->isVisible());
    QVERIFY(!downloads.canCancel());
    QVERIFY(downloads.installedMaps().isEmpty());
    QVERIFY(QDir(directory.path()).entryList({QStringLiteral(".map-*"), QStringLiteral(".extract-*")},
                                             QDir::Files | QDir::Hidden).isEmpty());

    auto *stack = window->property("pageStack").value<QObject *>();
    QVERIFY(stack);
    auto *layers = stack->property("layers").value<QObject *>();
    QVERIFY(layers);
    QVERIFY(QMetaObject::invokeMethod(layers, "clear"));
    QVERIFY(QMetaObject::invokeMethod(window, "openWikipedia",
        Q_ARG(QVariant, QPointF(7.434, 43.747)), Q_ARG(QVariant, QStringLiteral("New region")),
        Q_ARG(QVariant, QString()), Q_ARG(QVariant, QVariant::fromValue(nullptr))));
    waitForLayers(window);
    auto *downloadAction = window->findChild<QObject *>(QStringLiteral("downloadWikipediaMap"));
    QVERIFY(downloadAction);
    const auto unavailable = [window] {
        return sceneItem(window->contentItem(), QStringLiteral("wikiArticleUnavailable"));
    };
    QTRY_VERIFY(unavailable() && unavailable()->isVisible());
    QVERIFY(QMetaObject::invokeMethod(downloadAction, "trigger"));
    waitForLayers(window);
    const auto row = [window] { return sceneItem(window->contentItem(), QStringLiteral("offlineMapRow")); };
    QTRY_VERIFY(row() && row()->isVisible());
    QCOMPARE(row()->property("archiveName").toString(), QStringLiteral("New_region_2.wiki.obf.zip"));
    QVERIFY(!window->grabWindow().isNull());
    tap(row());
    QTRY_VERIFY(downloads.canCancel());
    QVERIFY(!window->close());
    auto *closeDialog = window->findChild<QObject *>(QStringLiteral("backgroundCloseDialog"));
    QVERIFY(closeDialog);
    QTRY_VERIFY(closeDialog->property("opened").toBool());
    auto *stop = sceneItem(window->contentItem(), QStringLiteral("stopOperationsAndClose"));
    QVERIFY(stop && stop->isEnabled());
    QVERIFY(!window->grabWindow().isNull());
    tap(stop);
    QTRY_VERIFY(downloads.activity().isEmpty());
    QTRY_VERIFY(!window->isVisible());
    QVERIFY(downloads.installedMaps().isEmpty());
}

void MapViewTest::opensDownloadDetailsOnPhone()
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
    engine.setInitialProperties({{QStringLiteral("downloads"), QVariant::fromValue(&downloads)},
                                 {QStringLiteral("width"), 390}, {QStringLiteral("height"), 720}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window);
    QVERIFY(QTest::qWaitForWindowExposed(window));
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

void MapViewTest::opensInstalledMapOnPhone()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto path = directory.filePath(QStringLiteral("Test_region.obf"));
    QVERIFY(QFile::link(testMap().toLocalFile(), path));
    MapDownloads downloads(directory.path(), QUrl::fromLocalFile(directory.filePath(QStringLiteral("missing.gz"))));
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("downloads"), QVariant::fromValue(&downloads)},
                                 {QStringLiteral("width"), 390}, {QStringLiteral("height"), 720}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window);
    QVERIFY(QTest::qWaitForWindowExposed(window));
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

void MapViewTest::managesLocalMapOnPhone()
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
    engine.setInitialProperties({{QStringLiteral("startupMaps"), QVariantList{file}},
                                 {QStringLiteral("downloads"), QVariant::fromValue(&downloads)},
                                 {QStringLiteral("width"), 390}, {QStringLiteral("height"), 720}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window);
    QVERIFY(QTest::qWaitForWindowExposed(window));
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

void MapViewTest::selectsLocalMapsOnPhone()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QVERIFY(QFile::copy(testMap().toLocalFile(), directory.filePath(QStringLiteral("Riga.obf"))));
    const auto index = directory.filePath(QStringLiteral("index.gz"));
    QVERIFY(MapDownloadFixtures::writeFile(index, MapDownloadFixtures::archiveBytes(
        "index.xml", "<osmand_regions mapversion=\"1\"/>", true)));
    MapDownloads downloads(directory.path(), QUrl::fromLocalFile(index));
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("downloads"), QVariant::fromValue(&downloads)},
                                 {QStringLiteral("width"), 390}, {QStringLiteral("height"), 720}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window);
    QVERIFY(QTest::qWaitForWindowExposed(window));
    window->showMaximized();
    QTRY_COMPARE(window->visibility(), QWindow::Maximized);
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
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("offlineLocalGroupHeader")));
    QCOMPARE(sceneItem(window->contentItem(), QStringLiteral("offlineLocalGroupHeader"))->property("text").toString(),
             QStringLiteral("Installed · Standard maps"));
    tap(QStringLiteral("selectLocalMapsButton"));
    tap(QStringLiteral("localMapSelection"));
    tap(QStringLiteral("batchBackupMapsButton"));
    QTRY_VERIFY(QFile::exists(directory.filePath(QStringLiteral("backup/Riga.obf"))));
    const auto selection = [window] {
        return sceneItem(window->contentItem(), QStringLiteral("localMapSelection"));
    };
    auto *batchResult = window->findChild<QObject *>(QStringLiteral("offlineBatchResult"));
    QVERIFY(batchResult);
    auto *accessibleResult = QAccessible::queryAccessibleInterface(batchResult);
    QVERIFY(accessibleResult);
    QCOMPARE(accessibleResult->role(), QAccessible::AlertMessage);
    QTRY_COMPARE(accessibleResult->text(QAccessible::Name), QStringLiteral("1 map(s) processed."));
    QTRY_VERIFY(selection() && !selection()->property("checked").toBool());
    tap(QStringLiteral("localMapSelection"));
    tap(QStringLiteral("batchRestoreMapsButton"));
    QTRY_VERIFY(QFile::exists(directory.filePath(QStringLiteral("Riga.obf"))));
    QTRY_VERIFY(selection() && !selection()->property("checked").toBool());
    tap(QStringLiteral("localMapSelection"));
    tap(QStringLiteral("batchDeleteMapsButton"));
    auto *dialog = window->findChild<QObject *>(QStringLiteral("deleteSelectedMapsDialog"));
    QVERIFY(dialog);
    QTRY_VERIFY(dialog->property("opened").toBool());
    QVERIFY(QFile::exists(directory.filePath(QStringLiteral("Riga.obf"))));
    QTest::keyClick(window, Qt::Key_Escape);
    QTRY_VERIFY(!dialog->property("visible").toBool());
    QVERIFY(QFile::exists(directory.filePath(QStringLiteral("Riga.obf"))));
    QVERIFY(QFile::remove(directory.filePath(QStringLiteral("Riga.obf"))));
    tap(QStringLiteral("batchBackupMapsButton"));
    QTRY_VERIFY(accessibleResult->text(QAccessible::Name).startsWith(
        QStringLiteral("0 succeeded; 1 failed:\nRiga.obf:")));
    QVERIFY(selection() && selection()->property("checked").toBool());
    saveScreenshot(window, QStringLiteral("phone-local-map-batch-error.png"));

    QVERIFY(QFile::copy(testMap().toLocalFile(), directory.filePath(QStringLiteral("Riga.obf"))));
    tap(QStringLiteral("batchBackupMapsButton"));
    QTRY_VERIFY(QFile::exists(directory.filePath(QStringLiteral("backup/Riga.obf"))));
    QTRY_COMPARE(accessibleResult->text(QAccessible::Name), QStringLiteral("1 map(s) processed."));
    saveScreenshot(window, QStringLiteral("phone-local-map-selection.png"));
}

void MapViewTest::includesManagedMapsOnRestore()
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

void MapViewTest::preservesUnavailableMapsOnRestore()
{
    const auto reopenRoot = qEnvironmentVariable("OSMLIN_MAP_REOPEN_FIXTURE");
    if (!reopenRoot.isEmpty()) {
        QSettings reopened(reopenRoot + "/settings.ini", QSettings::IniFormat);
        QQmlApplicationEngine engine(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
        QCOMPARE(engine.rootObjects().size(), 1);
        auto *map = engine.rootObjects().constFirst()->findChild<MapView *>();
        QVERIFY(map);
        MapSession session(*map, reopened);
        session.restore({QUrl::fromLocalFile(reopenRoot + "/Managed.obf")});
        const auto missing = reopenRoot + "/External.obf";
        const auto restored = QUrl::fromLocalFile(missing);
        QTRY_VERIFY(map->openedMaps().contains(restored));
        map->deactivateInstalledMap(restored);
        QTRY_VERIFY(!map->openedMaps().contains(restored));
        const auto relative = QDir::current().relativeFilePath(missing);
        const auto dotted = reopenRoot + "/./External.obf";
        QTRY_VERIFY(!reopened.value(QStringLiteral("map/files")).toStringList().contains(relative));
        QVERIFY(!reopened.value(QStringLiteral("map/files")).toStringList().contains(dotted));
        return;
    }
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    const auto managed = QUrl::fromLocalFile(directory.filePath(QStringLiteral("Managed.obf")));
    QVERIFY(QFile::copy(testMap().toLocalFile(), managed.toLocalFile()));
    const auto missing = directory.filePath(QStringLiteral("External.obf"));
    const auto relative = QDir::current().relativeFilePath(missing);
    const auto dotted = directory.path() + "/./External.obf";
    settings.setValue(QStringLiteral("map/files"), QStringList{testMap().toLocalFile(), relative, dotted});
    const QPointF center(24.1, 56.95);
    settings.setValue(QStringLiteral("map/center"), center);
    settings.setValue(QStringLiteral("map/zoom"), 12);

    {
        QQmlApplicationEngine engine(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
        QCOMPARE(engine.rootObjects().size(), 1);
        auto *map = engine.rootObjects().constFirst()->findChild<MapView *>();
        QVERIFY(map);
        MapSession session(*map, settings);
        session.restore({managed});
        const QList<QUrl> expected{testMap(), managed};
        QTRY_COMPARE(map->openedMaps(), expected);
        QTest::qWait(700);
        QVERIFY(settings.value(QStringLiteral("map/files")).toStringList().contains(relative));
        QVERIFY(settings.value(QStringLiteral("map/files")).toStringList().contains(dotted));
        QVERIFY(QFile::copy(testMap().toLocalFile(), missing));
        const auto restored = QUrl::fromLocalFile(missing);
        map->openMaps({testMap(), managed, restored});
        QTRY_VERIFY(map->openedMaps().contains(restored));
        map->deactivateInstalledMap(restored);
        QTRY_VERIFY(!map->openedMaps().contains(restored));
        QTRY_VERIFY(!settings.value(QStringLiteral("map/files")).toStringList().contains(relative));
        QVERIFY(!settings.value(QStringLiteral("map/files")).toStringList().contains(dotted));
        // Recreate the saved unavailable entries to exercise a separate restart below.
        settings.setValue(QStringLiteral("map/files"), QStringList{testMap().toLocalFile(), relative, dotted});
    }
    settings.sync();
    QProcess child;
    auto environment = QProcessEnvironment::systemEnvironment();
    environment.insert(QStringLiteral("OSMLIN_MAP_REOPEN_FIXTURE"), directory.path());
    child.setProcessEnvironment(environment);
    child.start(QCoreApplication::applicationFilePath(), {QStringLiteral("preservesUnavailableMapsOnRestore")});
    QVERIFY(child.waitForStarted());
    QVERIFY2(child.waitForFinished(60000), qPrintable(child.errorString()));
    QCOMPARE(child.exitStatus(), QProcess::NormalExit);
    QVERIFY2(child.exitCode() == 0, child.readAllStandardOutput().constData());
}


void MapViewTest::protectsLinkedDownloadedTrackWithTouch()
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

void MapViewTest::validatesRasterCatalogZoomDefaults()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QImage tile(256, 256, QImage::Format_ARGB32);
    tile.fill(Qt::blue);
    QByteArray image;
    QBuffer buffer(&image);
    QVERIFY(buffer.open(QIODevice::WriteOnly));
    QVERIFY(tile.save(&buffer, "PNG"));
    MapCatalog::Entry entry;
    entry.type = MapCatalog::Type::Sqlite;
    entry.fileName = QStringLiteral("raster.sqlitedb");
    const auto source = directory.filePath(QStringLiteral("source.sqlitedb"));
    const auto target = directory.filePath(entry.fileName);
    const auto install = [&](int zoom, const QString &minimum) {
        {
            auto db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), QStringLiteral("zoom-fixture"));
            db.setDatabaseName(source);
            if (!db.open())
                return false;
            QSqlQuery query(db);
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
        QSqlDatabase::removeDatabase(QStringLiteral("zoom-fixture"));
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

void MapViewTest::preservesRasterOnFailedUpdateWithTouch()
{
    using namespace MapDownloadFixtures;
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto source = directory.filePath(QStringLiteral("source.sqlitedb"));
    QImage tile(256, 256, QImage::Format_ARGB32);
    tile.fill(Qt::blue);
    QByteArray image;
    QBuffer imageBuffer(&image);
    QVERIFY(imageBuffer.open(QIODevice::WriteOnly));
    QVERIFY(tile.save(&imageBuffer, "PNG"));
    {
        auto db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), QStringLiteral("touch-raster"));
        db.setDatabaseName(source);
        QVERIFY(db.open());
        QSqlQuery query(db);
        QVERIFY(query.exec(QStringLiteral("CREATE TABLE tiles (x INTEGER, y INTEGER, z INTEGER, image BLOB)")));
        query.prepare(QStringLiteral("INSERT INTO tiles VALUES (0,0,17,?)"));
        query.addBindValue(image);
        QVERIFY(query.exec());
    }
    QSqlDatabase::removeDatabase(QStringLiteral("touch-raster"));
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
    waitForLayers(window);
    QTRY_VERIFY(downloads.activity().isEmpty());
    downloads.setCatalogType(int(MapCatalog::Type::Hillshade));
    auto *touch = QTest::createTouchDevice();
    const auto button = [window] { return sceneItem(window->contentItem(), QStringLiteral("updateMapButton")); };
    QTRY_VERIFY(button() && button()->isVisible());
    const auto position = sceneCenter(button());
    QTest::touchEvent(window, touch).press(0, position, window);
    QTest::touchEvent(window, touch).release(0, position, window);
    QTRY_VERIFY(downloads.activity().isEmpty());
    QTRY_VERIFY(!downloads.error().isEmpty());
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

void MapViewTest::retriesOfflineDownloadAfterRestartWithTouch()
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

void MapViewTest::duplicateMapConfirmationOnPhone()
{
    using namespace MapDownloadFixtures;
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QFile source(testMap().toLocalFile());
    QVERIFY(source.open(QIODevice::ReadOnly));
    const auto bytes = source.readAll();
    const auto archive = directory.filePath(QStringLiteral("New_region_2.obf.zip"));
    const auto index = directory.filePath(QStringLiteral("index.gz"));
    const auto old = directory.filePath(QStringLiteral("New_region.road.obf"));
    QVERIFY(writeFile(old, bytes));
    QVERIFY(writeFile(archive, archiveBytes("New_region_2.obf", bytes, false)));
    QVERIFY(writeFile(index, archiveBytes("index.xml",
        "<osmand_regions><group><region type=\"map\" name=\"New_region_2.obf.zip\"/></group></osmand_regions>", true)));
    MapDownloads downloads(directory.path(), QUrl::fromLocalFile(index), QUrl::fromLocalFile(archive));
    downloads.setMeteredConnectionProvider([] { return false; });
    downloads.setAvailableSpaceProvider([](const QString &) { return qint64(1000 * 1024 * 1024); });
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("downloads"), QVariant::fromValue(&downloads)},
                                 {QStringLiteral("startupMaps"), QVariantList{testMap()}},
                                 {QStringLiteral("width"), 390}, {QStringLiteral("height"), 720}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window);
    QVERIFY(QTest::qWaitForWindowExposed(window));
    auto *action = window->findChild<QObject *>(QStringLiteral("offlineMapsAction"));
    QVERIFY(action);
    QVERIFY(QMetaObject::invokeMethod(action, "trigger"));
    const auto item = [window](const char *name) { return sceneItem(window->contentItem(), QString::fromLatin1(name)); };
    QTRY_VERIFY(item("offlineMapRow") && item("offlineMapRow")->isVisible());
    waitForLayers(window);
    auto *touch = QTest::createTouchDevice();
    const auto tap = [window, touch](QQuickItem *control) {
        const auto position = sceneCenter(control);
        QTest::touchEvent(window, touch).press(0, position, window);
        QTest::touchEvent(window, touch).release(0, position, window);
    };
    tap(item("offlineMapRow"));
    auto *dialog = window->findChild<QObject *>(QStringLiteral("duplicateMapDialog"));
    QVERIFY(dialog);
    QTRY_VERIFY(dialog->property("opened").toBool());
    saveScreenshot(window, QStringLiteral("phone-duplicate-map.png"));
    QTRY_VERIFY(item("cancelDuplicateMap"));
    tap(item("cancelDuplicateMap"));
    QTRY_VERIFY(!dialog->property("opened").toBool());
    QVERIFY(!QFile::exists(directory.filePath(QStringLiteral("New_region.obf"))));
    tap(item("offlineMapRow"));
    QTRY_VERIFY(dialog->property("opened").toBool());
    QTRY_VERIFY(item("keepBothMaps"));
    tap(item("keepBothMaps"));
    QTRY_VERIFY(!dialog->property("opened").toBool());
    QTRY_VERIFY(QFile::exists(directory.filePath(QStringLiteral("New_region.obf"))));
    QFile oldMap(old);
    QVERIFY(oldMap.open(QIODevice::ReadOnly));
    QCOMPARE(oldMap.readAll(), bytes);
    delete window;
    QCoreApplication::processEvents();
}

void MapViewTest::activatesNewDownloadOnPhone_data()
{
    QTest::addColumn<bool>("validArchive");
    QTest::addColumn<bool>("metered");
    QTest::addColumn<bool>("lowSpace");
    QTest::newRow("completed-download") << true << false << false;
    QTest::newRow("failed-download") << false << false << false;
    QTest::newRow("metered-download") << true << true << false;
    QTest::newRow("low-space-download") << true << false << true;
}

void MapViewTest::sortsLocalResourcesWithTouch()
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
    engine.setInitialProperties({{QStringLiteral("downloads"), QVariant::fromValue(&downloads)},
                                 {QStringLiteral("width"), 480}, {QStringLiteral("height"), 853}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window && QTest::qWaitForWindowExposed(window));
    auto *action = window->findChild<QObject *>(QStringLiteral("offlineMapsAction"));
    QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
    waitForLayers(window);
    auto *touch = QTest::createTouchDevice();
    const auto tap = [window, touch](QQuickItem *control) {
        const auto point = sceneCenter(control);
        QTest::touchEvent(window, touch).press(0, point, window);
        QTest::touchEvent(window, touch).release(0, point, window);
    };
    auto *local = sceneItem(window->contentItem(), "localMapsTab");
    QTRY_VERIFY(local && local->isVisible());
    tap(local);
    QTRY_COMPARE(downloads.view(), MapDownloads::LocalMaps);
    auto *sort = sceneItem(window->contentItem(), "offlineLocalSort");
    QTRY_VERIFY(sort && sort->isVisible());
    revealControl(sort);
    tap(sort);
    auto *largest = sceneItem(window->contentItem(), "offlineLocalSort1");
    QTRY_VERIFY(largest && largest->isVisible());
    tap(largest);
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
    tap(sort);
    auto *reverse = sceneItem(window->contentItem(), "offlineLocalSort2");
    QTRY_VERIFY(reverse && reverse->isVisible());
    tap(reverse);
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

void MapViewTest::activatesNewDownloadOnPhone()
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
    engine.setInitialProperties({{QStringLiteral("downloads"), QVariant::fromValue(&downloads)},
                                 {QStringLiteral("backgroundNotifications"), QVariant::fromValue(notificationFixture.get())},
                                 {QStringLiteral("startupMaps"), QVariantList{testMap()}},
                                 {QStringLiteral("width"), 390}, {QStringLiteral("height"), 720}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window);
    QVERIFY(QTest::qWaitForWindowExposed(window));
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
    const auto tap = [window, touch](QQuickItem *control) {
        const auto position = sceneCenter(control);
        QTest::touchEvent(window, touch).press(0, position, window);
        QTest::touchEvent(window, touch).release(0, position, window);
    };
    auto *type = sceneItem(window->contentItem(), QStringLiteral("offlineMapType"));
    QVERIFY(type);
    tap(type);
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("offlineMapType1")));
    tap(sceneItem(window->contentItem(), QStringLiteral("offlineMapType1")));
    QCOMPARE(downloads.catalogType(), int(MapCatalog::Type::Roads));
    QTRY_VERIFY(!row() || !row()->isVisible());
    tap(type);
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("offlineMapType0")));
    tap(sceneItem(window->contentItem(), QStringLiteral("offlineMapType0")));
    QTRY_COMPARE(downloads.catalogType(), int(MapCatalog::Type::Standard));
    QTRY_VERIFY(row() && row()->isEnabled() && row()->isVisible());
    connect(&downloads, &MapDownloads::stateChanged, window, [&] {
        if (downloads.canCancel())
            window->hide();
    });
    saveScreenshot(window, QStringLiteral("phone-nested-catalog.png"));
    tap(row());
    if (lowSpace) {
        auto *dialog = window->findChild<QObject *>(QStringLiteral("lowSpaceDownloadDialog"));
        QVERIFY(dialog);
        const auto control = [window](const char *name) {
            return sceneItem(window->contentItem(), QString::fromLatin1(name));
        };
        QTRY_VERIFY(dialog->property("opened").toBool());
        QVERIFY(downloads.activity().isEmpty());
        saveScreenshot(window, QStringLiteral("phone-low-space-download.png"));
        QTRY_VERIFY(control("cancelLowSpaceMapDownload"));
        tap(control("cancelLowSpaceMapDownload"));
        QTRY_VERIFY(!dialog->property("opened").toBool());
        QVERIFY(downloads.installedMaps().isEmpty());
        tap(row());
        QTRY_VERIFY(dialog->property("opened").toBool());
        QTRY_VERIFY(control("confirmLowSpaceMapDownload"));
        tap(control("confirmLowSpaceMapDownload"));
    }
    if (metered) {
        auto *dialog = window->findChild<QObject *>(QStringLiteral("meteredDownloadDialog"));
        QVERIFY(dialog);
        const auto control = [window](const char *name) {
            return sceneItem(window->contentItem(), QString::fromLatin1(name));
        };
        QTRY_VERIFY(dialog->property("opened").toBool());
        QVERIFY(downloads.activity().isEmpty());
        QVERIFY(downloads.installedMaps().isEmpty());
        QTRY_VERIFY(control("cancelMeteredMapDownload"));
        tap(control("cancelMeteredMapDownload"));
        QTRY_VERIFY(!dialog->property("opened").toBool());
        QVERIFY(downloads.activity().isEmpty());
        tap(row());
        QTRY_VERIFY(dialog->property("opened").toBool());
        QTRY_VERIFY(control("confirmMeteredMapDownload"));
        tap(control("confirmMeteredMapDownload"));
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

void MapViewTest::updatesOpenMapOnPhone()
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
    engine.setInitialProperties({{QStringLiteral("downloads"), QVariant::fromValue(&downloads)},
                                 {QStringLiteral("startupMaps"), QVariantList{file}},
                                 {QStringLiteral("width"), 390}, {QStringLiteral("height"), 720}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window);
    QVERIFY(QTest::qWaitForWindowExposed(window));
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

void MapViewTest::appliesLiveMapUpdateWithTouch()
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
    engine.setInitialProperties({{"downloads", QVariant::fromValue(&downloads)}, {"startupMaps", QVariantList{base}},
                                 {"width", 390}, {"height", 720}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window && QTest::qWaitForWindowActive(window));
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
