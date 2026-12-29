#include "OfflineMapsTest.h"
#include "fixtures/MapDownloadFixtures.h"
#include "mapview/CheckedTouch.h"
#include "mapview/MainWindow.h"
#include "mapview/TestSupport.h"
#include "offline-maps/MapDownloads.h"

#include <QAccessible>
#include <QDir>
#include <QElapsedTimer>
#include <QSettings>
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

static void tapDialogButton(QQuickWindow *window, QPointingDevice *touch, const QString &text)
{
    auto *button = visibleItemWithText(window, text);
    QVERIFY(button);
    const auto topLeft = button->mapToScene(QPointF());
    const auto bottomRight = button->mapToScene(QPointF(button->width(), button->height()));
    qInfo() << "Dialog button" << text << "bounds" << topLeft << bottomRight;
    QVERIFY(window->contentItem()->contains(topLeft));
    QVERIFY(window->contentItem()->contains(bottomRight - QPointF(1, 1)));
    QSignalSpy clicked(button, SIGNAL(clicked()));
    QVERIFY(clicked.isValid());
    QVERIFY(CheckedTouch::tapControl(window, touch, button));
    QTRY_COMPARE(clicked.count(), 1);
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
    QTRY_COMPARE(window->width(), 390);
    QTRY_COMPARE(window->height(), 720);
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
    QTRY_COMPARE(accessibleResult->text(QAccessible::Name), QStringLiteral("1 map processed."));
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
    QTRY_VERIFY(visibleItemWithText(window, QStringLiteral("Permanently delete 1 selected map?")));
    const QRectF bounds(dialog->property("x").toReal(), dialog->property("y").toReal(),
                        dialog->property("width").toReal(), dialog->property("height").toReal());
    qInfo() << "Dialog bounds" << bounds;
    QVERIFY(bounds.width() > 0 && bounds.height() > 0);
    QVERIFY(bounds.left() >= 0 && bounds.top() >= 0);
    QVERIFY(bounds.right() <= window->width() && bounds.bottom() <= window->height());
    QVERIFY(qAbs(bounds.center().x() - window->width() / 2.0) <= 1);
    QVERIFY(qAbs(bounds.center().y() - window->height() / 2.0) <= 1);
    saveScreenshot(window, QStringLiteral("phone-local-map-delete-one.png"));
    QVERIFY(QFile::exists(directory.filePath(QStringLiteral("Riga.obf"))));
    tapDialogButton(window, touch, QStringLiteral("Cancel"));
    if (QTest::currentTestFailed())
        return;
    QTRY_VERIFY(!dialog->property("visible").toBool());
    QVERIFY(QFile::exists(directory.filePath(QStringLiteral("Riga.obf"))));
    QVERIFY(tapLocalMapControl(window, touch, QStringLiteral("batchDeleteMapsButton")));
    QTRY_VERIFY(dialog->property("opened").toBool());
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
    QTRY_COMPARE(accessibleResult->text(QAccessible::Name), QStringLiteral("1 map processed."));
    saveScreenshot(window, QStringLiteral("phone-local-map-selection.png"));

    QVERIFY(QFile::copy(testMap().toLocalFile(), directory.filePath(QStringLiteral("backup/Second.obf"))));
    downloads.refresh();
    QTRY_VERIFY(downloads.activity().isEmpty() && downloads.rowCount() == 2);
    auto *list = item("offlineMapsList");
    QVERIFY(list);
    for (int index : {0, 1}) {
        QQuickItem *row = nullptr;
        QTRY_VERIFY(QMetaObject::invokeMethod(list, "itemAtIndex", Q_RETURN_ARG(QQuickItem *, row),
                                              Q_ARG(int, index)) && row);
        auto *box = sceneItem(row, QStringLiteral("localMapSelection"));
        QVERIFY(box && !box->property("checked").toBool());
        QVERIFY(CheckedTouch::tapControl(window, touch, box));
        QTRY_VERIFY(box->property("checked").toBool());
    }
    QVERIFY(tapLocalMapControl(window, touch, QStringLiteral("batchDeleteMapsButton")));
    QTRY_VERIFY(dialog->property("opened").toBool());
    QTRY_VERIFY(visibleItemWithText(window, QStringLiteral("Permanently delete 2 selected maps?")));
    saveScreenshot(window, QStringLiteral("phone-local-map-delete-two.png"));
    tapDialogButton(window, touch, QStringLiteral("Cancel"));
    if (QTest::currentTestFailed())
        return;
    QTRY_VERIFY(!dialog->property("visible").toBool());
    QVERIFY(QFile::exists(directory.filePath(QStringLiteral("backup/Riga.obf"))));
    QVERIFY(QFile::exists(directory.filePath(QStringLiteral("backup/Second.obf"))));
    QVERIFY(tapLocalMapControl(window, touch, QStringLiteral("batchRestoreMapsButton")));
    QTRY_COMPARE(accessibleResult->text(QAccessible::Name), QStringLiteral("2 maps processed."));
    QVERIFY(QFile::exists(directory.filePath(QStringLiteral("Riga.obf"))));
    QVERIFY(QFile::exists(directory.filePath(QStringLiteral("Second.obf"))));
    saveScreenshot(window, QStringLiteral("phone-local-map-restore-two.png"));
    for (int index : {0, 1}) {
        QQuickItem *row = nullptr;
        QTRY_VERIFY(QMetaObject::invokeMethod(list, "itemAtIndex", Q_RETURN_ARG(QQuickItem *, row),
                                              Q_ARG(int, index)) && row);
        auto *box = sceneItem(row, QStringLiteral("localMapSelection"));
        QVERIFY(box && !box->property("checked").toBool());
        QVERIFY(CheckedTouch::tapControl(window, touch, box));
        QTRY_VERIFY(box->property("checked").toBool());
    }
    QVERIFY(tapLocalMapControl(window, touch, QStringLiteral("batchDeleteMapsButton")));
    QTRY_VERIFY(dialog->property("opened").toBool());
    tapDialogButton(window, touch, QStringLiteral("OK"));
    if (QTest::currentTestFailed())
        return;
    QTRY_VERIFY(!dialog->property("visible").toBool());
    QTRY_VERIFY(!QFile::exists(directory.filePath(QStringLiteral("Riga.obf"))));
    QTRY_VERIFY(!QFile::exists(directory.filePath(QStringLiteral("Second.obf"))));
    QVERIFY(QFile::copy(testMap().toLocalFile(), directory.filePath(QStringLiteral("Riga.obf"))));
    downloads.refresh();
    QTRY_VERIFY(downloads.activity().isEmpty() && downloads.rowCount() == 1);
    QTRY_VERIFY(selection() && selection()->isVisible() && !selection()->property("checked").toBool());
    QVERIFY(tapLocalMapControl(window, touch, QStringLiteral("localMapSelection")));
    QTRY_VERIFY(selection()->property("checked").toBool());
    QVERIFY(tapLocalMapControl(window, touch, QStringLiteral("batchDeleteMapsButton")));
    QTRY_VERIFY(dialog->property("opened").toBool());
    QTRY_VERIFY(visibleItemWithText(window, QStringLiteral("Permanently delete 1 selected map?")));
    tapDialogButton(window, touch, QStringLiteral("OK"));
    if (QTest::currentTestFailed())
        return;
    QTRY_VERIFY(!dialog->property("visible").toBool());
    QTRY_VERIFY(!QFile::exists(directory.filePath(QStringLiteral("Riga.obf"))));
}

static void writeLocalSortResources(const QTemporaryDir &directory)
{
    using namespace MapDownloadFixtures;
    QVERIFY(QDir(directory.path()).mkpath(QStringLiteral("backup")));
    QVERIFY(writeFile(directory.filePath(QStringLiteral("A.obf")), "a"));
    QVERIFY(writeFile(directory.filePath(QStringLiteral("B.obf")), "123456"));
    QVERIFY(writeFile(directory.filePath(QStringLiteral("C.road.obf")), "123456789"));
    QVERIFY(writeFile(directory.filePath(QStringLiteral("backup/D.obf")), "1234567890"));
    for (int i = 0; i < 12; ++i)
        QVERIFY(writeFile(directory.filePath(QStringLiteral("backup/extra%1.obf").arg(i, 2, 10, QLatin1Char('0'))), "x"));
}

static void checkSizeGroups(MapDownloads &downloads, int fileRole)
{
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
}

void OfflineMapsTest::sortsLocalResourcesWithTouch()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    writeLocalSortResources(directory);
    if (QTest::currentTestFailed())
        return;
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
    checkSizeGroups(downloads, fileRole);
    if (QTest::currentTestFailed())
        return;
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
