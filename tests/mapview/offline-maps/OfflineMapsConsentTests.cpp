#include <OsmAndCore/QtExtensions.h>
#include <OsmAndCore/Utilities.h>

#include "OfflineMapsTest.h"
#include "mapview/CheckedTouch.h"
#include "mapview/MainWindow.h"
#include "mapview/TestSupport.h"
#include "offline-maps/MapDownloads.h"
#include "fixtures/MapDownloadFixtures.h"

#include <QFile>
#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QSettings>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

using namespace MapViewTestSupport;

void OfflineMapsTest::duplicateMapConfirmationOnPhone()
{
    using namespace MapDownloadFixtures;
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QFile source(testMap().toLocalFile());
    QVERIFY(source.open(QIODevice::ReadOnly));
    const auto bytes = source.readAll();
    const auto archive = directory.filePath(QStringLiteral("Very_long_disposable_region_name_for_testing_narrow_windows_2.obf.zip"));
    const auto index = directory.filePath(QStringLiteral("index.gz"));
    const auto old = directory.filePath(QStringLiteral("Very_long_disposable_region_name_for_testing_narrow_windows.road.obf"));
    QVERIFY(writeFile(old, bytes));
    QVERIFY(writeFile(archive, archiveBytes("Very_long_disposable_region_name_for_testing_narrow_windows_2.obf", bytes, false)));
    QVERIFY(writeFile(index, archiveBytes("index.xml",
        "<osmand_regions><group><region type=\"map\" name=\"Very_long_disposable_region_name_for_testing_narrow_windows_2.obf.zip\"/></group></osmand_regions>", true)));
    MapDownloads downloads(directory.path(), QUrl::fromLocalFile(index), QUrl::fromLocalFile(archive));
    downloads.setMeteredConnectionProvider([] { return false; });
    downloads.setAvailableSpaceProvider([](const QString &) { return qint64(1000 * 1024 * 1024); });
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("downloads"), QVariant::fromValue(&downloads)},
                                 {QStringLiteral("startupMaps"), QVariantList{testMap()}},
                                 {QStringLiteral("width"), 280}, {QStringLiteral("height"), 720}});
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
    auto *heading = sceneItem(window->contentItem(), QStringLiteral("duplicateMapHeading"));
    QVERIFY(heading);
    QVERIFY(!heading->property("truncated").toBool());
    QVERIFY(heading->property("lineCount").toInt() > 1);
    auto *cancel = item("cancelDuplicateMap");
    auto *keep = item("keepBothMaps");
    QVERIFY(cancel && keep);
    QVERIFY(window->contentItem()->contains(sceneCenter(cancel)));
    QVERIFY(window->contentItem()->contains(sceneCenter(keep)));
    saveScreenshot(window, QStringLiteral("phone-duplicate-map.png"));
    QTRY_VERIFY(item("cancelDuplicateMap"));
    tap(item("cancelDuplicateMap"));
    QTRY_VERIFY(!dialog->property("opened").toBool());
    QTRY_VERIFY(dialog->property("presentations").toList().isEmpty());
    QVERIFY(!QFile::exists(directory.filePath(QStringLiteral("Very_long_disposable_region_name_for_testing_narrow_windows.obf"))));
    tap(item("offlineMapRow"));
    QTRY_VERIFY(dialog->property("opened").toBool());
    QTRY_VERIFY(item("keepBothMaps"));
    tap(item("keepBothMaps"));
    QTRY_VERIFY(!dialog->property("opened").toBool());
    QTRY_VERIFY(QFile::exists(directory.filePath(QStringLiteral("Very_long_disposable_region_name_for_testing_narrow_windows.obf"))));
    QFile oldMap(old);
    QVERIFY(oldMap.open(QIODevice::ReadOnly));
    QCOMPARE(oldMap.readAll(), bytes);
    delete window;
    QCoreApplication::processEvents();
}

void OfflineMapsTest::duplicateConsentReentryKeepsNextDialog()
{
    using namespace MapDownloadFixtures;
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto index = directory.filePath(QStringLiteral("index.gz"));
    QVERIFY(writeFile(index, archiveBytes("index.xml",
        "<osmand_regions><group><region type=\"map\" name=\"New_region_2.obf.zip\"/>"
        "<region type=\"map\" name=\"France_2.obf.zip\"/></group></osmand_regions>", true)));
    QVERIFY(writeFile(directory.filePath(QStringLiteral("New_region.road.obf")), "old A"));
    QVERIFY(writeFile(directory.filePath(QStringLiteral("France.road.obf")), "old B"));
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    settings.setValue(QStringLiteral("downloads/recoverableCatalogIds"), QStringList{QStringLiteral("France_2.obf.zip")});
    MapDownloads downloads(directory.path(), QUrl::fromLocalFile(index), {});
    downloads.setSettings(settings);
    downloads.setMeteredConnectionProvider([] { return false; });
    bool attempted = false;
    bool retried = false;
    downloads.setAvailableSpaceProvider([&](const QString &) {
        if (!attempted) {
            attempted = true;
            retried = downloads.retryRecoverableDownload();
        }
        return qint64(1000 * 1024 * 1024);
    });
    downloads.refresh();
    QTRY_VERIFY(downloads.activity().isEmpty());
    QSignalSpy prompts(&downloads, &MapDownloads::duplicateMapConfirmationRequested);
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("downloads"), QVariant::fromValue(&downloads)},
                                           {QStringLiteral("width"), 390}, {QStringLiteral("height"), 720}},
                                  MainWindowReady::Exposed);
    QVERIFY(window);
    downloads.download(QStringLiteral("New_region_2.obf.zip"));
    auto *dialog = window->findChild<QObject *>(QStringLiteral("duplicateMapDialog"));
    QVERIFY(dialog);
    QTRY_VERIFY(dialog->property("opened").toBool());
    QCOMPARE(prompts.size(), 1);
    const auto a = dialog->property("presentation").toULongLong();
    auto *touch = QTest::createTouchDevice();
    auto *accept = sceneItem(window->contentItem(), "keepBothMaps");
    QTRY_VERIFY(accept && accept->isVisible());
    QVERIFY(CheckedTouch::tapControl(window, touch, accept));
    QVERIFY(retried);
    QCOMPARE(prompts.size(), 2);
    const auto b = prompts.last().first().toULongLong();
    QVERIFY(a != b);
    QTRY_VERIFY(dialog->property("opened").toBool() && dialog->property("presentation").toULongLong() == b);
    auto *cancel = sceneItem(window->contentItem(), "cancelDuplicateMap");
    QTRY_VERIFY(cancel && cancel->isVisible());
    QVERIFY(CheckedTouch::tapControl(window, touch, cancel));
    QTRY_VERIFY(!dialog->property("opened").toBool());
    QTRY_VERIFY(downloads.activity().isEmpty());
    QVERIFY(downloads.retryRecoverableDownload());
    QCOMPARE(prompts.size(), 3);
    downloads.confirmDuplicateMap(b, false);
    QVERIFY(!downloads.retryRecoverableDownload());
    delete window;
    QCoreApplication::processEvents();
}
