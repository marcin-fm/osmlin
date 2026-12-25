#include <OsmAndCore/QtExtensions.h>
#include <OsmAndCore/Utilities.h>

#include "OfflineMapsTest.h"
#include "mapview/CheckedTouch.h"
#include "mapview/TestSupport.h"
#include "mapview/MainWindow.h"
#include "map/MapView.h"
#include "offline-maps/MapDownloads.h"
#include "fixtures/MapDownloadFixtures.h"
#include "location/MapLocation.h"
#include "places/Favorites.h"
#include "tracks/Tracks.h"
#include "backup/PlaceBackup.h"
#include "backup/CloudBackup.h"
#include "storage/StorageLocation.h"

#include <QFile>
#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QSignalSpy>
#include <QSettings>
#include <QTemporaryDir>
#include <QTcpServer>
#include <QTcpSocket>
#include <QtTest>

using namespace MapViewTestSupport;

namespace {
void resetFirstRunSettings()
{
    QSettings settings;
    settings.remove(QStringLiteral("firstRun"));
    settings.sync();
}

// Own the engine only; callers retain the objects passed as initial properties.
class FirstRunWindow
{
public:
    explicit FirstRunWindow(QVariantMap properties)
    {
        properties.insert(QStringLiteral("firstRun"), true);
        properties.insert(QStringLiteral("width"), 390);
        properties.insert(QStringLiteral("height"), 720);
        window = loadMainWindow(engine, properties, MainWindowReady::Exposed);
    }

    QQmlApplicationEngine engine;
    QQuickWindow *window = nullptr;
};

}

void OfflineMapsTest::firstRunLocationDeniedAndRetry()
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
    QTRY_VERIFY(button() && button()->isVisible() && button()->isEnabled());
    auto *touch = QTest::createTouchDevice();
    QCOMPARE(source->starts, 0);
    QVERIFY(CheckedTouch::tapControl(window, touch, button()));
    QTRY_VERIFY(window->property("firstRunLocating").toBool());
    QCOMPARE(source->starts, 1);
    emit source->errorOccurred(QGeoPositionInfoSource::AccessError);
    QTRY_VERIFY(!window->property("firstRunLocating").toBool());
    QVERIFY(window->property("firstRunLocationTimedOut").toBool());
    QCOMPARE(location.message(), QStringLiteral("Location access is unavailable. Check location permissions and services."));
    QTRY_VERIFY(button() && button()->isVisible() && button()->isEnabled());
    QVERIFY(CheckedTouch::tapControl(window, touch, button()));
    QTRY_VERIFY(window->property("firstRunLocating").toBool());
    QCOMPARE(source->starts, 2);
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
    QVERIFY(CheckedTouch::tapControl(window, touch, browseAll()));
    QTRY_COMPARE(downloads.rowCount(), 2);
    QTRY_VERIFY(!window->property("firstRunNearby").toBool());
    QVERIFY(window->property("firstRun").toBool());
    downloads.setRegions({});
    waitForLayers(window);
    const auto backButton = [window]() -> QQuickItem * {
        auto *stack = window->property("pageStack").value<QObject *>();
        auto *layers = stack ? stack->property("layers").value<QObject *>() : nullptr;
        auto *page = layers ? layers->property("currentItem").value<QObject *>() : nullptr;
        if (!page || page->objectName() != QLatin1String("firstRunOfflineMapsPage"))
            return nullptr;
        auto *action = page ? page->findChild<QObject *>(QStringLiteral("closeOfflineMapsAction")) : nullptr;
        if (!action)
            return nullptr;
        const auto find = [action](const auto &self, QQuickItem *item) -> QQuickItem * {
            if (item->isVisible() && item->property("action").value<QObject *>() == action)
                return item;
            for (auto *child : item->childItems())
                if (auto *found = self(self, child))
                    return found;
            return nullptr;
        };
        return find(find, window->contentItem());
    };
    QTRY_VERIFY(backButton());
    QVERIFY(CheckedTouch::tapControl(window, touch, backButton()));
    QTRY_VERIFY(button() && button()->isVisible() && button()->isEnabled());
    QVERIFY(CheckedTouch::tapControl(window, touch, button()));
    QTRY_VERIFY(window->property("firstRunLocating").toBool());
    source->report(QPointF(2.0, 48.0), 2);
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
    waitForLayers(window);
    QTRY_VERIFY(backButton());
    QVERIFY(CheckedTouch::tapControl(window, touch, backButton()));
    QTRY_VERIFY(button() && button()->isVisible() && button()->isEnabled());
    QVERIFY(CheckedTouch::tapControl(window, touch, button()));
    QTRY_VERIFY(window->property("firstRunLocating").toBool());
    source->report(QPointF(2.0, 48.0), 3);
    QTRY_VERIFY(window->property("firstRunNearby").toBool());
    auto *filter = sceneItem(window->contentItem(), "regionFilter");
    QTRY_VERIFY(filter && filter->isVisible());
    filter->forceActiveFocus();
    QTRY_VERIFY(filter->hasActiveFocus());
    QTest::keyClick(window, Qt::Key_G);
    QTRY_VERIFY(!window->property("firstRunNearby").toBool());
    QTRY_COMPARE(downloads.filter(), QStringLiteral("g"));
    resetFirstRunSettings();
}

void OfflineMapsTest::firstRunRestoreNavigation()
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
    FirstRunWindow fixture({{QStringLiteral("downloads"), QVariant::fromValue(&downloads)},
                            {QStringLiteral("location"), QVariant::fromValue(&location)},
                            {QStringLiteral("storageLocation"), QVariant::fromValue(&storage)},
                            {QStringLiteral("placeBackup"), QVariant::fromValue(&backup)},
                            {QStringLiteral("cloudBackup"), QVariant::fromValue(&cloud)}});
    auto *window = fixture.window;
    QVERIFY(window);
    auto *touch = QTest::createTouchDevice();
    auto *locationTimer = window->findChild<QObject *>("firstRunLocationTimer");
    QVERIFY(locationTimer);
    // File restore cancels location and ignores a late fix.
    const auto file = [window] { return sceneItem(window->contentItem(), "firstRunRestoreFile"); };
    QTRY_VERIFY(file() && file()->isVisible());
    auto *locate = sceneItem(window->contentItem(), "firstRunLocation");
    QVERIFY(locate && QMetaObject::invokeMethod(locate, "clicked"));
    QVERIFY(window->property("firstRunLocating").toBool());
    QVERIFY(locationTimer->property("running").toBool());
    QVERIFY(CheckedTouch::tapControl(window, touch, file()));
    QTRY_VERIFY(window->property("firstRunRestoring").toBool());
    QVERIFY(!window->property("firstRunLocating").toBool());
    QVERIFY(!locationTimer->property("running").toBool());
    source->report(QPointF(2.0, 48.0), 1);
    QVERIFY(window->property("firstRunRestoring").toBool());
    QVERIFY(!sceneItem(window->contentItem(), "skipFirstRunDownload"));
    auto *dialog = window->findChild<QObject *>("placeBackupDialog");
    QVERIFY(dialog && QMetaObject::invokeMethod(dialog, "close"));
    QTRY_VERIFY(file() && file()->isVisible());
    QVERIFY(!window->property("firstRunRestoring").toBool());
    QVERIFY(window->property("firstRun").toBool());
    locate = sceneItem(window->contentItem(), "firstRunLocation");
    QVERIFY(locate && QMetaObject::invokeMethod(locate, "clicked"));
    QVERIFY(window->property("firstRunLocating").toBool());
    QVERIFY(locationTimer->property("running").toBool());
    // Storage navigation also cancels location.
    auto *storageButton = sceneItem(window->contentItem(), "firstRunStorage");
    QVERIFY(storageButton && storageButton->isVisible());
    QVERIFY(CheckedTouch::tapControl(window, touch, storageButton));
    auto *storagePage = window->findChild<QObject *>("storageLocationPage");
    QTRY_VERIFY(storagePage);
    QVERIFY(!window->property("firstRunLocating").toBool());
    QVERIFY(!locationTimer->property("running").toBool());
    source->report(QPointF(4.0, 48.0), 3);
    QVERIFY(!sceneItem(window->contentItem(), "skipFirstRunDownload"));
    QVERIFY(QMetaObject::invokeMethod(storagePage, "closeRequested"));
    QTRY_VERIFY(file() && file()->isVisible());
    locate = sceneItem(window->contentItem(), "firstRunLocation");
    QVERIFY(locate && QMetaObject::invokeMethod(locate, "clicked"));
    QVERIFY(window->property("firstRunLocating").toBool());
    QVERIFY(locationTimer->property("running").toBool());
    // Cloud restore retains the first-run state after a late fix.
    auto *cloudButton = sceneItem(window->contentItem(), "firstRunRestoreCloud");
    QVERIFY(cloudButton && cloudButton->isVisible());
    QVERIFY(CheckedTouch::tapControl(window, touch, cloudButton));
    QTRY_VERIFY(window->property("firstRunRestoring").toBool());
    QVERIFY(!window->property("firstRunLocating").toBool());
    QVERIFY(!locationTimer->property("running").toBool());
    source->report(QPointF(3.0, 48.0), 2);
    QVERIFY(!sceneItem(window->contentItem(), "skipFirstRunDownload"));
    auto *cloudPage = window->findChild<QObject *>("cloudBackupPage");
    QVERIFY(cloudPage && QMetaObject::invokeMethod(cloudPage, "closeRequested"));
    QTRY_VERIFY(file() && file()->isVisible());
    QVERIFY(window->property("firstRun").toBool());
}

void OfflineMapsTest::firstRunRestoreObligationSurvivesExternalBackupEntry()
{
    resetFirstRunSettings();
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    MapDownloads downloads(directory.path(), QUrl::fromLocalFile(directory.filePath("missing.gz")));
    Favorites favorites(directory.filePath("favorites.gpx"));
    Tracks tracks(directory.filePath("tracks"));
    PlaceBackup backup(favorites, tracks);
    QSettings settings(directory.filePath("settings.ini"), QSettings::IniFormat);
    StorageLocation storage(settings, directory.path());
    MapLocation location(new TestPositionSource);
    FirstRunWindow fixture({{QStringLiteral("downloads"), QVariant::fromValue(&downloads)},
                            {QStringLiteral("location"), QVariant::fromValue(&location)},
                            {QStringLiteral("storageLocation"), QVariant::fromValue(&storage)},
                            {QStringLiteral("placeBackup"), QVariant::fromValue(&backup)}});
    auto *window = fixture.window;
    QVERIFY(window);
    auto *touch = QTest::createTouchDevice();
    auto *file = sceneItem(window->contentItem(), QStringLiteral("firstRunRestoreFile"));
    QVERIFY(file && CheckedTouch::tapControl(window, touch, file));
    QTRY_VERIFY(window->property("firstRunRestoring").toBool());
    auto *dialog = window->findChild<QObject *>(QStringLiteral("placeBackupDialog"));
    auto *welcome = window->findChild<QObject *>(QStringLiteral("firstRunDialog"));
    QVERIFY(dialog && welcome);
    QSignalSpy completed(dialog, SIGNAL(firstRunRestoreClosed()));
    QVERIFY(completed.isValid());
    const auto externalFile = QUrl::fromLocalFile(directory.filePath("incoming.osf"));
    const QString externalName = QStringLiteral("incoming.osf");
    QVERIFY(QMetaObject::invokeMethod(window, "openExternalBackup",
                                      Q_ARG(QVariant, QVariant(externalFile)),
                                      Q_ARG(QVariant, QVariant(externalName))));
    QTRY_VERIFY(dialog->property("opened").toBool());
    QVERIFY(dialog->property("firstRunRestorePending").toBool());
    QCOMPARE(dialog->property("externalFile").toUrl(), externalFile);
    QCOMPARE(dialog->property("externalName").toString(), externalName);
    QVERIFY(dialog->property("importingExternal").toBool());
    auto *description = sceneItem(window->contentItem(), QStringLiteral("backupFileDescription"));
    QVERIFY(description);
    QVERIFY(description->property("text").toString().contains(externalName));
    auto *close = sceneItem(window->contentItem(), QStringLiteral("placeBackupDialogClose"));
    QVERIFY(close && close->isVisible());
    QVERIFY(CheckedTouch::tapControl(window, touch, close));
    QTRY_COMPARE(completed.size(), 1);
    QTRY_VERIFY(!window->property("firstRunRestoring").toBool());
    QVERIFY(window->property("firstRun").toBool());
    QTRY_VERIFY(welcome->property("visible").toBool());
    QCOMPARE(dialog->property("externalFile").toUrl(), QUrl());
    QVERIFY(dialog->property("externalName").toString().isEmpty());
    QCoreApplication::processEvents();
    QCOMPARE(completed.size(), 1);
}

void OfflineMapsTest::firstRunRestoreObligationSurvivesManualEntry()
{
    resetFirstRunSettings();
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    MapDownloads downloads(directory.path(), QUrl::fromLocalFile(directory.filePath("missing.gz")));
    Favorites favorites(directory.filePath("favorites.gpx"));
    Tracks tracks(directory.filePath("tracks"));
    PlaceBackup backup(favorites, tracks);
    QSettings settings(directory.filePath("settings.ini"), QSettings::IniFormat);
    StorageLocation storage(settings, directory.path());
    MapLocation location(new TestPositionSource);
    FirstRunWindow fixture({{QStringLiteral("downloads"), QVariant::fromValue(&downloads)},
                            {QStringLiteral("location"), QVariant::fromValue(&location)},
                            {QStringLiteral("storageLocation"), QVariant::fromValue(&storage)},
                            {QStringLiteral("placeBackup"), QVariant::fromValue(&backup)}});
    auto *window = fixture.window;
    QVERIFY(window);
    auto *touch = QTest::createTouchDevice();
    auto *file = sceneItem(window->contentItem(), QStringLiteral("firstRunRestoreFile"));
    QVERIFY(file && CheckedTouch::tapControl(window, touch, file));
    QTRY_VERIFY(window->property("firstRunRestoring").toBool());
    auto *dialog = window->findChild<QObject *>(QStringLiteral("placeBackupDialog"));
    auto *welcome = window->findChild<QObject *>(QStringLiteral("firstRunDialog"));
    QVERIFY(dialog && welcome);
    QSignalSpy completed(dialog, SIGNAL(firstRunRestoreClosed()));
    QVERIFY(completed.isValid());
    auto *action = window->findChild<QObject *>(QStringLiteral("placeBackupAction"));
    QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
    QTRY_VERIFY(dialog->property("opened").toBool());
    QVERIFY(dialog->property("firstRunRestorePending").toBool());
    auto *close = sceneItem(window->contentItem(), QStringLiteral("placeBackupDialogClose"));
    QVERIFY(close && close->isVisible());
    QVERIFY(CheckedTouch::tapControl(window, touch, close));
    QTRY_COMPARE(completed.size(), 1);
    QTRY_VERIFY(!window->property("firstRunRestoring").toBool());
    QVERIFY(window->property("firstRun").toBool());
    QTRY_VERIFY(welcome->property("visible").toBool());
    QCoreApplication::processEvents();
    QCOMPARE(completed.size(), 1);
}

void OfflineMapsTest::firstRunContinueKeepsDownload()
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
    FirstRunWindow fixture({{QStringLiteral("downloads"), QVariant::fromValue(&downloads)}});
    auto *window = fixture.window;
    QVERIFY(window);
    auto *touch = QTest::createTouchDevice();
    const auto manual = [window] { return sceneItem(window->contentItem(), "firstRunManual"); };
    QTRY_VERIFY(manual() && manual()->isVisible());
    QVERIFY(CheckedTouch::tapControl(window, touch, manual()));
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
    QVERIFY(CheckedTouch::tapControl(window, touch, skip()));
    QTRY_VERIFY(!window->property("firstRun").toBool());
    QVERIFY(downloads.canCancel());
    downloads.cancel();
}

void OfflineMapsTest::firstRunDownloadCancelAndStorage()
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
    FirstRunWindow fixture({{QStringLiteral("downloads"), QVariant::fromValue(&downloads)},
                            {QStringLiteral("storageLocation"), QVariant::fromValue(&storage)}});
    auto *window = fixture.window;
    QVERIFY(window);
    auto *touch = QTest::createTouchDevice();
    const auto manual = [window] { return sceneItem(window->contentItem(), "firstRunManual"); };
    QTRY_VERIFY(manual() && manual()->isVisible());
    QVERIFY(CheckedTouch::tapControl(window, touch, manual()));
    waitForLayers(window);
    downloads.download("New_region_2.obf.zip");
    QTRY_VERIFY(downloads.canCancel());
    const auto cancel = [window] { return sceneItem(window->contentItem(), "cancelDownloadButton"); };
    QTRY_VERIFY(cancel() && cancel()->isVisible());
    revealControl(cancel());
    QVERIFY(CheckedTouch::tapControl(window, touch, cancel()));
    const auto confirm = [window] { return sceneItem(window->contentItem(), "confirmCancelDownloadButton"); };
    QTRY_VERIFY(confirm() && confirm()->isVisible());
    QVERIFY(CheckedTouch::tapControl(window, touch, confirm()));
    QTRY_VERIFY(!downloads.canCancel());
    const auto storageButton = [window] { return sceneItem(window->contentItem(), "firstRunMapsStorage"); };
    QTRY_VERIFY(storageButton() && storageButton()->isVisible() && storageButton()->isEnabled());
    revealControl(storageButton());
    QVERIFY(CheckedTouch::tapControl(window, touch, storageButton()));
    const auto storagePage = [window] { return window->findChild<QObject *>("storageLocationPage"); };
    QTRY_VERIFY(storagePage());
    QVERIFY(window->property("firstRunStorageFromMaps").toBool());
    QVERIFY(QMetaObject::invokeMethod(storagePage(), "closeRequested"));
    QTRY_VERIFY(storageButton() && storageButton()->isVisible());
    QVERIFY(!window->property("firstRunStorageFromMaps").toBool());
    auto *setup = window->findChild<QObject *>("firstRunDialog");
    QVERIFY(setup && !setup->property("visible").toBool());
    QVERIFY(window->property("firstRun").toBool());
}

void OfflineMapsTest::firstRunResumesMapSelection()
{
    resetFirstRunSettings();
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto regionsPath = directory.filePath("regions.ocbf");
    QVERIFY(!regionsPath.isEmpty());
    const auto guard = scopedRegionsFile(regionsPath.toUtf8());
    MapDownloads downloads(directory.path(), QUrl::fromLocalFile(directory.filePath("missing.gz")));
    QCOMPARE(downloads.regionBoundariesPath(), regionsPath);
    QVERIFY(!downloads.regionBoundariesAvailable());
    // Manual selection is saved and restored on the next launch.
    {
        FirstRunWindow fixture({{QStringLiteral("downloads"), QVariant::fromValue(&downloads)}});
        auto *window = fixture.window;
        QVERIFY(window);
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
        FirstRunWindow fixture({{QStringLiteral("downloads"), QVariant::fromValue(&downloads)}});
        auto *window = fixture.window;
        QVERIFY(window);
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
        FirstRunWindow fixture({{QStringLiteral("downloads"), QVariant::fromValue(&downloads)}});
        auto *window = fixture.window;
        QVERIFY(window);
        QTRY_VERIFY(window->property("firstRunNearbyFallback").toBool());
        QVERIFY(!window->property("firstRunNearby").toBool());
        settings.sync();
        QVERIFY(!settings.value(QStringLiteral("firstRun/nearby")).toBool());
        QVERIFY(settings.value(QStringLiteral("firstRun/nearbyPending")).toBool());
    }
    {
        FirstRunWindow fixture({{QStringLiteral("downloads"), QVariant::fromValue(&downloads)}});
        auto *window = fixture.window;
        QVERIFY(window);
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
    // A real boundaries fixture lets pending nearby selection resume.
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
        FirstRunWindow fixture({{QStringLiteral("downloads"), QVariant::fromValue(&downloads)}});
        auto *window = fixture.window;
        QVERIFY(window);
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

void OfflineMapsTest::firstRunLowSpaceRecovery()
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
    FirstRunWindow fixture({{QStringLiteral("downloads"), QVariant::fromValue(&downloads)},
                            {QStringLiteral("storageLocation"), QVariant::fromValue(&storage)}});
    auto *window = fixture.window;
    QVERIFY(window);
    auto *touch = QTest::createTouchDevice();
    const auto manual = [window] { return sceneItem(window->contentItem(), "firstRunManual"); };
    QTRY_VERIFY(manual() && manual()->isVisible());
    QVERIFY(CheckedTouch::tapControl(window, touch, manual()));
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
    QVERIFY(CheckedTouch::tapControl(window, touch, storageButton()));
    QTRY_VERIFY(window->findChild<QObject *>("storageLocationPage"));
    QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject *>("storageLocationPage"), "closeRequested"));
    QTRY_VERIFY(storageButton() && storageButton()->isVisible());
}

void OfflineMapsTest::firstRunManualAndOfflineFailure()
{
    resetFirstRunSettings();
    QTemporaryDir directory;
    MapDownloads downloads(directory.path(), QUrl::fromLocalFile(directory.filePath(QStringLiteral("missing.gz"))));
    auto *source = new TestPositionSource;
    MapLocation location(source);
    FirstRunWindow fixture({{QStringLiteral("downloads"), QVariant::fromValue(&downloads)},
                            {QStringLiteral("location"), QVariant::fromValue(&location)}});
    auto *window = fixture.window;
    QVERIFY(window);
    const auto manual = [window] { return sceneItem(window->contentItem(), QStringLiteral("firstRunManual")); };
    QTRY_VERIFY(manual() && manual()->isVisible());
    auto *touch = QTest::createTouchDevice();
    auto *locate = sceneItem(window->contentItem(), "firstRunLocation");
    QVERIFY(locate && QMetaObject::invokeMethod(locate, "clicked"));
    QVERIFY(window->property("firstRunLocating").toBool());
    QVERIFY(CheckedTouch::tapControl(window, touch, manual()));
    QVERIFY(!window->property("firstRunLocating").toBool());
    source->report(QPointF(2.0, 48.0), 1);
    QVERIFY(!window->property("firstRunNearby").toBool());
    QTRY_VERIFY(!downloads.error().isEmpty());
    auto *back = window->findChild<QObject *>(QStringLiteral("closeOfflineMapsAction"));
    QVERIFY(back && QMetaObject::invokeMethod(back, "trigger"));
    QTRY_VERIFY(manual() && manual()->isVisible());
    QSettings settings;
    settings.sync();
    QCOMPARE(settings.value(QStringLiteral("firstRun/stage")).toString(), QStringLiteral("welcome"));
    QVERIFY(!settings.value(QStringLiteral("firstRun/nearby")).toBool());
    QVERIFY(!settings.value(QStringLiteral("firstRun/nearbyPending")).toBool());
    auto *skip = sceneItem(window->contentItem(), QStringLiteral("firstRunSkip"));
    QVERIFY(skip && skip->isVisible());
    QVERIFY(CheckedTouch::tapControl(window, touch, skip));
    QTRY_VERIFY(!window->property("firstRun").toBool());
}

void OfflineMapsTest::firstRunSkip()
{
    resetFirstRunSettings();
    QTemporaryDir directory;
    MapDownloads downloads(directory.path(), QUrl::fromLocalFile(directory.filePath(QStringLiteral("missing.gz"))));
    auto *source = new TestPositionSource;
    MapLocation location(source);
    FirstRunWindow fixture({{QStringLiteral("downloads"), QVariant::fromValue(&downloads)},
                            {QStringLiteral("location"), QVariant::fromValue(&location)}});
    auto *window = fixture.window;
    QVERIFY(window);
    QSignalSpy completed(window, SIGNAL(firstRunCompleted()));
    QVERIFY(completed.isValid());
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
    QTRY_COMPARE(completed.size(), 1);
    QTRY_VERIFY(QSettings().value(QStringLiteral("firstRun/completed")).toBool());
    QVERIFY(!window->property("firstRunLocating").toBool());
    source->report(QPointF(2.0, 48.0), 1);
    QVERIFY(!window->property("firstRun").toBool());
    QVERIFY(!sceneItem(window->contentItem(), "skipFirstRunDownload"));
    QVERIFY(downloads.activity().isEmpty());
    QVERIFY(downloads.error().isEmpty());
}

void OfflineMapsTest::firstRunIgnoresNonStandardMapInstalls()
{
    resetFirstRunSettings();
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    MapDownloads downloads(directory.path(), QUrl::fromLocalFile(directory.filePath("missing.gz")));
    FirstRunWindow fixture({{QStringLiteral("downloads"), QVariant::fromValue(&downloads)}});
    auto *window = fixture.window;
    QVERIFY(window);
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

void OfflineMapsTest::firstRunOpensInstalledMap()
{
    resetFirstRunSettings();
    QTemporaryDir directory;
    QVERIFY(QFile::copy(testMap().toLocalFile(), directory.filePath("Initial.obf")));
    QVERIFY(MapDownloadFixtures::writeFile(directory.filePath("Fixture.otf"), "font"));
    MapDownloads downloads(directory.path(), QUrl::fromLocalFile(directory.filePath("missing.gz")));
    FirstRunWindow fixture({{QStringLiteral("downloads"), QVariant::fromValue(&downloads)}});
    auto *window = fixture.window;
    QVERIFY(window);
    const auto manual = [window] { return sceneItem(window->contentItem(), "firstRunManual"); };
    QTRY_VERIFY(manual() && manual()->isVisible());
    auto *touch = QTest::createTouchDevice();
    QVERIFY(CheckedTouch::tapControl(window, touch, manual()));
    waitForLayers(window);
    auto *setup = window->findChild<QObject *>(QStringLiteral("firstRunDialog"));
    QVERIFY(setup);
    QTRY_VERIFY(!setup->property("visible").toBool());
    const auto localTab = [window] { return sceneItem(window->contentItem(), "localMapsTab"); };
    QTRY_VERIFY(localTab() && localTab()->isVisible() && localTab()->isEnabled());
    QVERIFY(!window->grabWindow().isNull());
    QVERIFY(CheckedTouch::tapControl(window, touch, localTab()));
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
    QVERIFY(CheckedTouch::tapControl(window, touch, openMap()));
    QTRY_VERIFY(!window->property("firstRun").toBool());
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    QTRY_VERIFY(map->mapAvailable());
}
