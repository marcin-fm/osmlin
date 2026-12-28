#include "OfflineMapsTest.h"
#include "fixtures/MapDownloadFixtures.h"
#include "mapview/TestSupport.h"
#include "offline-maps/MapDownloads.h"

#include <QAccessible>
#include <QElapsedTimer>
#include <QFile>
#include <QPointer>
#include <QQmlApplicationEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QTemporaryDir>
#include <QVariant>
#include <QtTest>

using namespace MapViewTestSupport;

static bool tapLocalMapControl(QQuickWindow *window, QPointingDevice *touch, const QString &name)
{
    QPointer<QQuickItem> item = sceneItem(window->contentItem(), name);
    if (!item || !item->isVisible() || !item->isEnabled())
        return false;
    if (name != QLatin1String("localMapsTab")) {
        // Header and list layouts change when the view, selection, and result change.
        // Observe two rendered frames and require the target geometry to remain stable.
        QSignalSpy frames(window, &QQuickWindow::frameSwapped);
        if (!frames.isValid())
            return false;
        QElapsedTimer deadline;
        deadline.start();
        window->update();
        if (!frames.wait(5000) || !item)
            return false;
        while (true) {
            const auto topLeft = item->mapToScene(QPointF());
            const auto bottomRight = item->mapToScene(QPointF(item->width(), item->height()));
            const int remaining = 5000 - int(deadline.elapsed());
            if (remaining <= 0)
                return false;
            window->update();
            if (!frames.wait(remaining) || !item || !item->isVisible() || !item->isEnabled())
                return false;
            if (topLeft == item->mapToScene(QPointF())
                && bottomRight == item->mapToScene(QPointF(item->width(), item->height())))
                break;
        }
    }
    QSignalSpy clicked(item, SIGNAL(clicked()));
    if (!clicked.isValid())
        return false;
    const auto position = sceneCenter(item);
    QTest::touchEvent(window, touch).press(0, position, window);
    QTest::touchEvent(window, touch).release(0, position, window);
    return clicked.count() == 1;
}

static void selectInstalledMap(QQuickWindow *window, QPointingDevice *touch,
                               MapDownloads &downloads)
{
    const auto item = [window](const char *name) { return sceneItem(window->contentItem(), QString::fromLatin1(name)); };
    const auto selection = [&] { return item("localMapSelection"); };
    QTRY_VERIFY2(item("localMapsTab") && item("localMapsTab")->isVisible() && item("localMapsTab")->isEnabled(),
                 "Local maps tab must be visible and enabled before opening Local maps");
    QVERIFY2(tapLocalMapControl(window, touch, QStringLiteral("localMapsTab")), "Unable to tap Local maps tab");
    QTRY_COMPARE(downloads.view(), MapDownloads::LocalMaps);
    QTRY_VERIFY2(downloads.activity().isEmpty(), "Local maps catalog must settle before selection");
    QTRY_VERIFY(item("offlineLocalGroupHeader"));
    QCOMPARE(item("offlineLocalGroupHeader")->property("text").toString(),
             QStringLiteral("Installed · Standard maps"));
    QTRY_VERIFY2(item("selectLocalMapsButton") && item("selectLocalMapsButton")->isVisible()
                 && item("selectLocalMapsButton")->isEnabled(),
                 "Select local maps button must be visible and enabled after Local maps layout settles");
    QVERIFY2(tapLocalMapControl(window, touch, QStringLiteral("selectLocalMapsButton")), "Unable to tap Select local maps");
    QTRY_VERIFY2(selection() && selection()->isVisible(),
                 "Local map checkbox must be visible after entering selection mode");
    QVERIFY2(!selection()->property("checked").toBool(),
             "Local map checkbox must start unchecked before selecting it");
    QVERIFY2(tapLocalMapControl(window, touch, QStringLiteral("localMapSelection")), "Unable to tap the local map checkbox");
    QTRY_VERIFY2(selection() && selection()->isVisible() && selection()->property("checked").toBool(),
                 "Local map checkbox must be checked before batch backup");
}

void OfflineMapsTest::selectsLocalMapsOnPhone()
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
    const auto item = [window](const char *name) { return sceneItem(window->contentItem(), QString::fromLatin1(name)); };
    const auto selection = [&] { return item("localMapSelection"); };
    selectInstalledMap(window, touch, downloads);
    if (QTest::currentTestFailed())
        return;
    QVERIFY2(item("batchBackupMapsButton") && item("batchBackupMapsButton")->isVisible()
             && item("batchBackupMapsButton")->isEnabled(), "Batch backup must be enabled for the selected map");
    QVERIFY2(tapLocalMapControl(window, touch, QStringLiteral("batchBackupMapsButton")), "Unable to tap batch backup");
    QTRY_VERIFY(QFile::exists(directory.filePath(QStringLiteral("backup/Riga.obf"))));
    auto *batchResult = window->findChild<QObject *>(QStringLiteral("offlineBatchResult"));
    QVERIFY(batchResult);
    auto *accessibleResult = QAccessible::queryAccessibleInterface(batchResult);
    QVERIFY(accessibleResult);
    QCOMPARE(accessibleResult->role(), QAccessible::AlertMessage);
    QTRY_COMPARE(accessibleResult->text(QAccessible::Name), QStringLiteral("1 map(s) processed."));
    QTRY_VERIFY(selection() && !selection()->property("checked").toBool());
    QVERIFY2(tapLocalMapControl(window, touch, QStringLiteral("localMapSelection")), "Unable to select the local map for restore");
    QTRY_VERIFY2(selection() && selection()->isVisible() && selection()->property("checked").toBool(),
                 "Local map checkbox must be checked before batch restore");
    QVERIFY2(item("batchRestoreMapsButton") && item("batchRestoreMapsButton")->isVisible()
             && item("batchRestoreMapsButton")->isEnabled(), "Batch restore must be enabled for the selected map");
    QVERIFY2(tapLocalMapControl(window, touch, QStringLiteral("batchRestoreMapsButton")), "Unable to tap batch restore");
    QTRY_VERIFY(QFile::exists(directory.filePath(QStringLiteral("Riga.obf"))));
    QTRY_VERIFY(selection() && !selection()->property("checked").toBool());
    QVERIFY2(tapLocalMapControl(window, touch, QStringLiteral("localMapSelection")), "Unable to select the local map for delete");
    QTRY_VERIFY2(selection() && selection()->isVisible() && selection()->property("checked").toBool(),
                 "Local map checkbox must be checked before batch delete");
    QVERIFY2(item("batchDeleteMapsButton") && item("batchDeleteMapsButton")->isVisible()
             && item("batchDeleteMapsButton")->isEnabled(), "Batch delete must be enabled for the selected map");
    QVERIFY2(tapLocalMapControl(window, touch, QStringLiteral("batchDeleteMapsButton")), "Unable to tap batch delete");
    auto *dialog = window->findChild<QObject *>(QStringLiteral("deleteSelectedMapsDialog"));
    QVERIFY(dialog);
    QTRY_VERIFY(dialog->property("opened").toBool());
    QVERIFY(QFile::exists(directory.filePath(QStringLiteral("Riga.obf"))));
    QTest::keyClick(window, Qt::Key_Escape);
    QTRY_VERIFY(!dialog->property("visible").toBool());
    QVERIFY(QFile::exists(directory.filePath(QStringLiteral("Riga.obf"))));
    QVERIFY(QFile::remove(directory.filePath(QStringLiteral("Riga.obf"))));
    QVERIFY2(selection() && selection()->isVisible() && selection()->property("checked").toBool(),
             "Local map checkbox must remain visible and checked before retrying batch backup");
    QVERIFY2(tapLocalMapControl(window, touch, QStringLiteral("batchBackupMapsButton")), "Unable to attempt backup with Riga.obf missing");
    QTRY_VERIFY(accessibleResult->text(QAccessible::Name).startsWith(
        QStringLiteral("0 succeeded; 1 failed:\nRiga.obf:")));
    QVERIFY(selection() && selection()->property("checked").toBool());
    saveScreenshot(window, QStringLiteral("phone-local-map-batch-error.png"));

    QVERIFY(QFile::copy(testMap().toLocalFile(), directory.filePath(QStringLiteral("Riga.obf"))));
    QVERIFY2(selection() && selection()->isVisible() && selection()->property("checked").toBool(),
             "Local map checkbox must remain visible and checked before retrying batch backup");
    QVERIFY2(tapLocalMapControl(window, touch, QStringLiteral("batchBackupMapsButton")), "Unable to tap batch backup after restoring Riga.obf");
    QTRY_VERIFY(QFile::exists(directory.filePath(QStringLiteral("backup/Riga.obf"))));
    QTRY_COMPARE(accessibleResult->text(QAccessible::Name), QStringLiteral("1 map(s) processed."));
    saveScreenshot(window, QStringLiteral("phone-local-map-selection.png"));
}
