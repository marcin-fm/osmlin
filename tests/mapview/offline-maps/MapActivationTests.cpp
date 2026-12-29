#include <OsmAndCore/QtExtensions.h>

#include "OfflineMapsTest.h"
#include "DownloadArchive.h"
#include "mapview/CheckedTouch.h"
#include "mapview/MainWindow.h"
#include "mapview/TestSupport.h"
#include "map/MapView.h"
#include "search/MapSearch.h"
#include "offline-maps/MapDownloads.h"
#include "fixtures/MapDownloadFixtures.h"

#include <QByteArray>
#include <QDateTime>
#include <QFile>
#include <QQmlApplicationEngine>
#include <QQmlComponent>
#include <QQuickWindow>
#include <QSettings>
#include <QTemporaryDir>
#include <QtTest>

using namespace MapViewTestSupport;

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

template<class Row, class Tap>
static void approveMeteredRetry(QQuickWindow *window, QPointingDevice *touch, MapDownloads &downloads,
                                QObject *notifications, const Row &row, const Tap &tapWhenReady)
{
    auto *dialog = window->findChild<QObject *>(QStringLiteral("meteredDownloadDialog"));
    QVERIFY(dialog);
    QTRY_VERIFY(dialog->property("opened").toBool());
    QVERIFY(downloads.activity().isEmpty());
    QVERIFY(downloads.installedMaps().isEmpty());
    QVERIFY(tapWhenReady("cancelMeteredMapDownload"));
    QTRY_VERIFY(!dialog->property("opened").toBool());
    QVERIFY(downloads.activity().isEmpty());
    QVERIFY(!notifications->property("sawDownload").toBool());
    QVERIFY(CheckedTouch::tapControl(window, touch, row()));
    QTRY_VERIFY(dialog->property("opened").toBool());
    QVERIFY(tapWhenReady("confirmMeteredMapDownload"));
}

void OfflineMapsTest::activatesNewDownloadOnPhone()
{
    using namespace MapDownloadFixtures;
    QFETCH(bool, validArchive);
    QFETCH(bool, metered);
    QFETCH(bool, lowSpace);
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    OfflineMapFixtures::DownloadArchive endpoint;
    endpoint.prepare(directory, validArchive);
    if (QTest::currentTestFailed())
        return;
    MapDownloads downloads(directory.path(), QUrl::fromLocalFile(endpoint.catalog),
                           QUrl::fromLocalFile(endpoint.archive));
    downloads.setMeteredConnectionProvider([metered] { return metered; });
    if (lowSpace)
        downloads.setAvailableSpaceProvider([size = endpoint.size](const QString &) { return size; });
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
        approveMeteredRetry(window, touch, downloads, notificationFixture.get(), row, tapWhenReady);
        if (QTest::currentTestFailed())
            return;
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

static void writeMapUpdate(const QString &path, const QString &zipPath,
                           const QString &indexPath, qint64 timestamp)
{
    using namespace MapDownloadFixtures;
    QFile source(QStringLiteral(OSMLIN_TEST_MAP));
    QVERIFY(source.open(QIODevice::ReadOnly));
    const auto oldMap = source.readAll();
    // This fixture ends with versionConfirm; override its date immediately before that field.
    const auto versionConfirm = QByteArray::fromHex("800202");
    QVERIFY(oldMap.endsWith(versionConfirm));
    const auto update = oldMap.chopped(versionConfirm.size()) + obfDateField(timestamp) + versionConfirm;
    const auto zip = archiveBytes("Test_region_2.obf", update, false);
    QVERIFY(writeFile(path, oldMap));
    QVERIFY(writeFile(zipPath, zip));
    QVERIFY(writeFile(indexPath, archiveBytes("index.xml",
        "<osmand_regions><region type=\"map\" name=\"Test_region_2.obf.zip\" timestamp=\""
        + QByteArray::number(timestamp) + "\" containerSize=\"" + QByteArray::number(zip.size())
        + "\" contentSize=\"" + QByteArray::number(update.size()) + "\"/></osmand_regions>", true)));
}

void OfflineMapsTest::updatesOpenMapOnPhone()
{
    using namespace MapDownloadFixtures;
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    constexpr qint64 timestamp = 1767225600000;
    const auto path = directory.filePath(QStringLiteral("Test_region.obf"));
    const auto file = QUrl::fromLocalFile(path);
    const auto zipPath = directory.filePath(QStringLiteral("Test_region_2.obf.zip"));
    const auto indexPath = directory.filePath(QStringLiteral("index.gz"));
    writeMapUpdate(path, zipPath, indexPath, timestamp);
    if (QTest::currentTestFailed())
        return;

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
