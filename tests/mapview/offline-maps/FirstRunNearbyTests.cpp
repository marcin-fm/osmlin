#include <OsmAndCore/QtExtensions.h>
#include <OsmAndCore/Utilities.h>

#include "OfflineMapsTest.h"
#include "mapview/TestSupport.h"
#include "map/MapView.h"
#include "offline-maps/MapDownloads.h"
#include "fixtures/MapDownloadFixtures.h"
#include "location/MapLocation.h"

#include <QDateTime>
#include <QByteArray>
#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QScopeGuard>
#include <QSettings>
#include <QTemporaryDir>
#include <QtTest>

using namespace MapViewTestSupport;

namespace {
void resetFirstRunSettings()
{
    QSettings settings;
    settings.remove(QStringLiteral("firstRun"));
    settings.sync();
}
}

namespace {
enum LocationScenario { Cached, Synchronous, Simulated, Estimated, TimeoutRetry, Stale };
}

void OfflineMapsTest::firstRunWaitsForPositionUpdate_data()
{
    QTest::addColumn<int>("scenario");
    QTest::newRow("cached-display") << int(Cached);
    QTest::newRow("synchronous-fix") << int(Synchronous);
    QTest::newRow("simulation") << int(Simulated);
    QTest::newRow("estimated-fix") << int(Estimated);
    QTest::newRow("timeout-retry") << int(TimeoutRetry);
    QTest::newRow("stale-fix") << int(Stale);
}

void OfflineMapsTest::firstRunWaitsForPositionUpdate()
{
    const auto now = QDateTime::currentDateTimeUtc().addSecs(-10);
    const auto fix = [now](double lon, int seconds) {
        return QGeoPositionInfo(QGeoCoordinate(48, lon), now.addSecs(seconds));
    };
    QFETCH(int, scenario);
    resetFirstRunSettings();
    const auto cleanup = qScopeGuard([] { resetFirstRunSettings(); });
    QTemporaryDir directory;
    MapDownloads downloads(directory.path());
    auto *source = new TestPositionSource;
    if (scenario != Stale)
        source->cached = fix(2, 1);
    MapLocation location(source);
    if (scenario == Cached) {
        QVERIFY(location.startUpdates());
        QVERIFY(location.coordinate().isValid()); // Cached display remains available elsewhere.
    } else if (scenario == Synchronous) {
        source->synchronous = fix(3, 2);
    } else if (scenario == Simulated) {
        location.beginSimulation();
        location.setSimulatedFix(fix(4, 3));
    } else if (scenario == Estimated) {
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
    if (scenario == Synchronous) {
        QTRY_VERIFY(!window->property("firstRunLocating").toBool());
        QTRY_VERIFY(sceneItem(window->contentItem(), "skipFirstRunDownload"));
    } else {
        QVERIFY(window->property("firstRunLocating").toBool());
        if (scenario == Stale) {
            emit source->positionUpdated(QGeoPositionInfo(QGeoCoordinate(48, 9), now.addSecs(-3600)));
            QVERIFY(window->property("firstRunLocating").toBool());
            QVERIFY(!location.fix().isValid());
        }
        if (scenario == TimeoutRetry) {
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
        if (scenario == TimeoutRetry) {
            // Retry must ignore the older cached fix and accept a callback at
            // the same timestamp as the device fix received after timeout.
            emit source->positionUpdated(source->cached);
            QVERIFY(window->property("firstRunLocating").toBool());
            emit source->positionUpdated(fix(7, 5));
        } else if (scenario == Stale) {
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
             scenario == Synchronous ? 3.0 : scenario == TimeoutRetry ? 7.0 : 2.0);
}

void OfflineMapsTest::firstRunDownloadsRegionsAndRetries()
{
    const auto fixture = qEnvironmentVariable("OSMLIN_TEST_REGIONS");
    if (fixture.isEmpty())
        QSKIP("Set OSMLIN_TEST_REGIONS to the upstream regions.ocbf fixture");
    resetFirstRunSettings();
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto guard = scopedRegionsFile(directory.filePath("regions.ocbf").toUtf8());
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
    resetFirstRunSettings();
}

template<typename Tap>
static void persistNearbyFallback(QQuickWindow *window, TestPositionSource *source, const Tap &tap)
{
    auto *button = sceneItem(window->contentItem(), "firstRunLocation");
    QTRY_VERIFY(button && button->isVisible());
    tap(button);
    source->report(QPointF(17.0, -12.0), 1);
    QTRY_VERIFY(window->property("firstRunNearbyFallback").toBool());
    QSettings settings;
    settings.sync();
    QVERIFY(settings.value(QStringLiteral("firstRun/nearbyPending")).toBool());
}

static void launchNearbyWindow(QQmlApplicationEngine &engine, MapDownloads &downloads,
                               MapLocation &location, const QString &phase, QQuickWindow *&window)
{
    engine.setInitialProperties({{QStringLiteral("downloads"), QVariant::fromValue(&downloads)},
                                 {QStringLiteral("location"), QVariant::fromValue(&location)},
                                 {QStringLiteral("firstRun"), true},
                                 {QStringLiteral("width"), 480}, {QStringLiteral("height"), 853}});
    if (phase == QStringLiteral("write"))
        resetFirstRunSettings();
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window && QTest::qWaitForWindowExposed(window));
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    map->setMapDownloads(&downloads);
}

void OfflineMapsTest::firstRunNearbyProcessRestart()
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
    QQuickWindow *window = nullptr;
    launchNearbyWindow(engine, downloads, location, phase, window);
    if (QTest::currentTestFailed())
        return;
    auto *touch = QTest::createTouchDevice();
    const auto tap = [&](QQuickItem *item) {
        revealControl(item);
        const auto point = sceneCenter(item);
        QTest::touchEvent(window, touch).press(0, point, window);
        QTest::touchEvent(window, touch).release(0, point, window);
    };
    if (phase == QStringLiteral("write")) {
        persistNearbyFallback(window, source, tap);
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

void OfflineMapsTest::firstRunManualNavigationCancelsNearby()
{
    const auto fixture = qEnvironmentVariable("OSMLIN_TEST_REGIONS");
    if (fixture.isEmpty())
        QSKIP("Set OSMLIN_TEST_REGIONS to the upstream regions.ocbf fixture");
    for (int scenario = 0; scenario < 6; ++scenario) {
        resetFirstRunSettings();
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const auto guard = scopedRegionsFile(directory.filePath("regions.ocbf").toUtf8());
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
    resetFirstRunSettings();
}

void OfflineMapsTest::firstRunManualAfterNearbyFallback()
{
    const auto fixture = qEnvironmentVariable("OSMLIN_TEST_REGIONS");
    if (fixture.isEmpty())
        QSKIP("Set OSMLIN_TEST_REGIONS to the upstream regions.ocbf fixture");
    resetFirstRunSettings();
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto guard = scopedRegionsFile(directory.filePath("regions.ocbf").toUtf8());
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
    resetFirstRunSettings();
}
