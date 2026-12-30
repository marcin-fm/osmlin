#include "MapViewTest.h"
#include "mapview/tracks/TrackBackupExportTest.h"
#include "mapview/TestSupport.h"
#include "mapview/CheckedTouch.h"
#include "fixtures/WaypointGroup.h"
#include "mapview/MainWindow.h"
#include "backup/PlaceBackup.h"
#include "places/Favorites.h"
#include "tracks/Tracks.h"
#include "fixtures/MapDownloadFixtures.h"

#include <QAccessible>
#include <QDir>
#include <QFile>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQmlExpression>
#include <QJSValue>
#include <QQuickWindow>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

using namespace MapViewTestSupport;

namespace {
struct TrackFolderControls
{
    QQuickWindow *window = nullptr;
    QPointingDevice *touch = QTest::createTouchDevice();

    QQuickItem *item(const char *name) const
    {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    }

    bool trigger(const char *name) const
    {
        auto *action = window->findChild<QObject *>(QString::fromLatin1(name));
        return action && QMetaObject::invokeMethod(action, "trigger");
    }

    void pressAndRelease(const QPoint &position) const
    {
        QTest::touchEvent(window, touch).press(0, position, window);
        QTest::touchEvent(window, touch).release(0, position, window);
    }
};

struct TrackFolderMenu : TrackFolderControls
{
    bool tap(const char *name) const
    {
        auto *control = item(name);
        if (!control || !control->isVisible() || !control->isEnabled())
            return false;
        const auto position = sceneCenter(control);
        pressAndRelease(position);
        return true;
    }

    bool popupVisible(const char *name) const
    {
        const auto *popup = window->findChild<QObject *>(QString::fromLatin1(name));
        return popup && popup->property("visible").toBool();
    }

    QString deleteWarning() const
    {
        const auto *label = item("deleteTrackFolderConfirmationText");
        return label && label->isVisible() ? label->property("text").toString() : QString();
    }

    bool chooseFolderAction(const char *name) const
    {
        if (!QTest::qWaitFor([&] { return !popupVisible("trackFolderMenu"); })
            || !QTest::qWaitForWindowActive(window))
            return false;
        waitForLayers(window);
        if (QTest::currentTestFailed())
            return false;
        if (!QTest::qWaitFor([&] {
            const auto *button = item("manageTrackFolders");
            const auto *list = item("trackFiles");
            return button && list && button->isVisible() && button->isEnabled()
                && list->contains(list->mapFromScene(sceneCenter(button)));
        }))
            return false;
        const auto frame = window->grabWindow();
        const auto *button = item("manageTrackFolders");
        const auto *list = item("trackFiles");
        if (frame.isNull() || !button || !list || !button->isVisible() || !button->isEnabled()
            || !list->contains(list->mapFromScene(sceneCenter(button))))
            return false;
        if (!tap("manageTrackFolders"))
            return false;
        if (!QTest::qWaitFor([&] {
            const auto *action = item(name);
            return popupVisible("trackFolderMenu") && action && action->isVisible() && action->isEnabled();
        }))
            return false;
        return tap(name);
    }
};
}

void MapViewTest::restoresTrackFolderPositionWithTouch()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    Tracks tracks(directory.path());
    QVERIFY(tracks.createFolder({}, QStringLiteral("Sample 01")));
    for (int index = 0; index < 40; ++index)
        QVERIFY(tracks.createFolder(QStringLiteral("Sample 01"), QStringLiteral("Subfolder %1").arg(index)));
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("width"), 360}, {QStringLiteral("height"), 580},
                                           {QStringLiteral("tracks"), QVariant::fromValue(&tracks)}},
                                  MainWindowReady::Exposed);
    QVERIFY(window);
    const TrackFolderMenu menu{{window}};
    QVERIFY(menu.trigger("tracksAction"));
    QTRY_VERIFY(menu.item("trackFolder-Sample 01"));
    waitForLayers(window);
    QVERIFY(menu.tap("trackFolder-Sample 01"));
    QTRY_COMPARE(menu.item("tracksPage")->property("folder").toString(), QStringLiteral("Sample 01"));
    auto *list = menu.item("trackFiles");
    QVERIFY(list);
    waitForLayers(window);
    QTRY_VERIFY(list->property("contentHeight").toReal() > list->height());
    QTest::qWait(300);
    const qreal initialY = list->property("contentY").toReal();
    const QPoint start = list->mapToScene(QPointF(list->width() * 0.5, list->height() * 0.8)).toPoint();
    const QPoint end = list->mapToScene(QPointF(list->width() * 0.5, list->height() * 0.25)).toPoint();
    for (const QString &child : {QStringLiteral("Subfolder 20"), QStringLiteral("Subfolder 7")}) {
        const QString path = QStringLiteral("Sample 01/") + child;
        const QByteArray name = (QStringLiteral("trackFolder-") + path).toUtf8();
        for (int attempt = 0; attempt < 8; ++attempt) {
            auto *candidate = menu.item(name.constData());
            if (candidate && list->contains(list->mapFromScene(sceneCenter(candidate)))
                && qAbs(list->property("contentY").toReal() - initialY) > 1)
                break;
            QTest::touchEvent(window, menu.touch).press(0, start, window);
            for (int step = 1; step <= 8; ++step) {
                QTest::qWait(35);
                QTest::touchEvent(window, menu.touch).move(0, start + (end - start) * step / 8, window);
            }
            QTest::touchEvent(window, menu.touch).release(0, end, window);
            QTRY_VERIFY(!list->property("moving").toBool());
        }
        auto *row = menu.item(name.constData());
        QVERIFY(row && list->contains(list->mapFromScene(sceneCenter(row))));
        QVERIFY(qAbs(list->property("contentY").toReal() - initialY) > 1);
        if (child == QStringLiteral("Subfolder 20")) {
            QVERIFY(!list->property("atYBeginning").toBool());
            QVERIFY(!list->property("atYEnd").toBool());
        } else
            QVERIFY(list->property("atYEnd").toBool());
        for (int repeat = 0; repeat < 2; ++repeat) {
            const qreal before = list->property("contentY").toReal();
            const qreal rowOffset = list->mapFromScene(sceneCenter(row)).y();
            QPointF center;
            QVERIFY(CheckedTouch::centerVisibleThroughClips(row, center));
            QSignalSpy clicked(row, SIGNAL(clicked()));
            QVERIFY(clicked.isValid());
            QVERIFY(menu.tap(name.constData()));
            QTRY_COMPARE(clicked.count(), 1);
            QTRY_COMPARE(menu.item("tracksPage")->property("folder").toString(), path);
            QVERIFY(menu.trigger("backFromTracksAction"));
            QTRY_COMPARE(menu.item("tracksPage")->property("folder").toString(), QStringLiteral("Sample 01"));
            QTRY_VERIFY(qAbs(list->property("contentY").toReal() - before) < 2);
            row = menu.item(name.constData());
            QVERIFY(row && list->contains(list->mapFromScene(sceneCenter(row))));
            qInfo() << "folder return" << child << repeat << "contentY" << before
                    << list->property("contentY") << "row offset" << rowOffset
                    << list->mapFromScene(sceneCenter(row)).y();
            QVERIFY(qAbs(list->mapFromScene(sceneCenter(row)).y() - rowOffset) < 2);
        }
    }
}

void MapViewTest::managesTrackFoldersWithTouch()
{
    using namespace MapDownloadFixtures;
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto source = directory.filePath(QStringLiteral("River.gpx"));
    QVERIFY(writeFile(source, waypointGroupGpx));
    Tracks tracks(directory.filePath(QStringLiteral("tracks")));
    Favorites favorites(directory.filePath(QStringLiteral("favorites.gpx")));
    PlaceBackup backup(favorites, tracks);
    QVERIFY(tracks.createFolder({}, QStringLiteral("Trips")));
    QVERIFY(tracks.importGpx(QUrl::fromLocalFile(source), QStringLiteral("Trips")));
    for (int index = 0; index < 20; ++index)
        QVERIFY(tracks.createFolder(QStringLiteral("Trips"), QStringLiteral("Sample %1").arg(index)));
    const auto originalFolders = tracks.folders();
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                           {QStringLiteral("tracks"), QVariant::fromValue(&tracks)},
                                           {QStringLiteral("placeBackup"), QVariant::fromValue(&backup)}},
                                  MainWindowReady::Exposed);
    QVERIFY(window);
    const TrackFolderMenu menu{{window}};
    QVERIFY(menu.trigger("tracksAction"));
    QTRY_VERIFY(menu.item("trackFolder-Trips") && menu.item("trackFolder-Trips")->isVisible());
    waitForLayers(window);
    QVERIFY(menu.tap("trackFolder-Trips"));
    QTRY_COMPARE(menu.item("tracksPage")->property("folder").toString(), QStringLiteral("Trips"));
    QTRY_VERIFY(menu.item("trackEntry") && menu.item("trackEntry")->isVisible());
    QTRY_VERIFY(menu.item("trackFolderStatistics") && menu.item("trackFolderStatistics")->isVisible());
    QVERIFY(menu.item("trackFolderStatistics")->property("text").toString().contains("Tracks: 1"));
    waitForLayers(window);
    auto *viewport = menu.item("trackFiles");
    QVERIFY(viewport);
    for (int attempt = 0; attempt < 8
         && !viewport->contains(viewport->mapFromScene(sceneCenter(menu.item("manageTrackFolders")))); ++attempt) {
        const auto start = viewport->mapToScene(QPointF(viewport->width() / 2, viewport->height() * 0.25)).toPoint();
        const auto finish = viewport->mapToScene(QPointF(viewport->width() / 2, viewport->height() * 0.8)).toPoint();
        QTest::touchEvent(window, menu.touch).press(0, start, window);
        for (int step = 1; step <= 8; ++step) {
            QTest::qWait(25);
            QTest::touchEvent(window, menu.touch).move(0, start + (finish - start) * step / 8, window);
        }
        QTest::touchEvent(window, menu.touch).release(0, finish, window);
        QTest::qWait(300);
    }
    QTRY_VERIFY(menu.item("trackFiles")->contains(
        menu.item("trackFiles")->mapFromScene(sceneCenter(menu.item("manageTrackFolders")))));
    QTRY_VERIFY(!viewport->property("moving").toBool());
    QTest::qWait(500);
    QCOMPARE(menu.item("tracksPage")->property("folder").toString(), QStringLiteral("Trips"));
    qInfo() << "FOLDER TARGET" << sceneCenter(menu.item("manageTrackFolders"))
            << "viewport" << viewport->mapToScene(QPointF(0, 0)) << viewport->size()
            << "contentY" << viewport->property("contentY");
    saveScreenshot(window, QStringLiteral("track-menu-touch-target.png"));
    QSignalSpy folderClicks(menu.item("manageTrackFolders"), SIGNAL(clicked()));
    QVERIFY(folderClicks.isValid());
    QVERIFY(menu.tap("manageTrackFolders"));
    QTRY_COMPARE(folderClicks.size(), 1);
    QTRY_VERIFY(menu.popupVisible("trackFolderMenu"));
    QTest::keyClick(window, Qt::Key_Escape);
    QTRY_VERIFY(!menu.popupVisible("trackFolderMenu"));
    QVERIFY(menu.tap("manageTrackFolders"));
    QTRY_COMPARE(folderClicks.size(), 2);
    QTRY_VERIFY(menu.popupVisible("trackFolderMenu"));
    auto *deleteAction = menu.item("deleteTrackFolderAction");
    QVERIFY(deleteAction && deleteAction->isVisible());
    const QPoint stalePosition = sceneCenter(deleteAction);
    auto *list = menu.item("trackFiles");
    QVERIFY(list);
    const auto previousY = list->property("contentY").toReal();
    list->setProperty("contentY", previousY + 10);
    QTRY_VERIFY(list->property("contentY").toReal() != previousY);
    QTRY_VERIFY(!menu.popupVisible("trackFolderMenu"));
    QString visibleFolder;
    int hitCount = 0;
    QVERIFY(list->contains(list->mapFromScene(stalePosition)));
    for (int index = 0; index < 20; ++index) {
        const auto path = QStringLiteral("Trips/Sample %1").arg(index);
        auto *row = sceneItem(window->contentItem(), QStringLiteral("trackFolder-") + path);
        if (row && row->isVisible() && row->contains(row->mapFromScene(stalePosition))) {
            visibleFolder = path;
            ++hitCount;
        }
    }
    QVERIFY(!visibleFolder.isEmpty());
    QCOMPARE(hitCount, 1);
    menu.pressAndRelease(stalePosition);
    QVERIFY(!menu.popupVisible("deleteTrackFolderDialog"));
    QVERIFY(tracks.folders().contains(QStringLiteral("Trips")));
    QTRY_COMPARE(menu.item("tracksPage")->property("folder").toString(), visibleFolder);
    QVERIFY(menu.trigger("backFromTracksAction"));
    QTRY_COMPARE(menu.item("tracksPage")->property("folder").toString(), QStringLiteral("Trips"));
    for (int attempt = 0; attempt < 8
         && !list->contains(list->mapFromScene(sceneCenter(menu.item("manageTrackFolders")))); ++attempt) {
        const auto start = list->mapToScene(QPointF(list->width() / 2, list->height() * 0.25)).toPoint();
        const auto finish = list->mapToScene(QPointF(list->width() / 2, list->height() * 0.8)).toPoint();
        QTest::touchEvent(window, menu.touch).press(0, start, window);
        for (int step = 1; step <= 8; ++step) {
            QTest::qWait(25);
            QTest::touchEvent(window, menu.touch).move(0, start + (finish - start) * step / 8, window);
        }
        QTest::touchEvent(window, menu.touch).release(0, finish, window);
        QTest::qWait(300);
    }
    QTRY_VERIFY(!list->property("moving").toBool());
    QTest::qWait(500);
    QTRY_VERIFY(menu.item("manageTrackFolders") && menu.item("manageTrackFolders")->isVisible());
    QCOMPARE(menu.item("tracksPage")->property("folder").toString(), QStringLiteral("Trips"));
    // Folder changes update the header layout asynchronously. Do not send the
    // touch until the actual target has returned inside the clipped viewport.
    QTRY_VERIFY_WITH_TIMEOUT(list->contains(list->mapFromScene(
        sceneCenter(menu.item("manageTrackFolders")))), 2000);
    QSignalSpy reopenedClicks(menu.item("manageTrackFolders"), SIGNAL(clicked()));
    QVERIFY(reopenedClicks.isValid());
    QVERIFY(menu.tap("manageTrackFolders"));
    QTRY_COMPARE(reopenedClicks.size(), 1);
    QTRY_VERIFY(menu.popupVisible("trackFolderMenu"));
    QVERIFY(menu.tap("deleteTrackFolderAction"));
    QTRY_VERIFY(menu.popupVisible("deleteTrackFolderDialog"));
    QCOMPARE(menu.deleteWarning(), QStringLiteral("Delete Trips and its contents, including 1 saved track?"));
    QTest::keyClick(window, Qt::Key_Escape);
    QTRY_VERIFY(!menu.popupVisible("deleteTrackFolderDialog"));
    QCOMPARE(tracks.folders(), originalFolders);
    for (int index = 0; index < 20; ++index)
        QVERIFY(tracks.removeFolder(QStringLiteral("Trips/Sample %1").arg(index)));
    saveScreenshot(window, QStringLiteral("phone-track-folder-statistics.png"));
    auto *stack = window->property("pageStack").value<QObject *>();
    QVERIFY(stack);
    auto *layers = stack->property("layers").value<QObject *>();
    QVERIFY(layers);
    QVERIFY2(menu.chooseFolderAction("newTrackFolderAction"), "newTrackFolderAction before page pop");
    QTRY_VERIFY(menu.item("trackFolderName") && menu.item("trackFolderName")->isVisible());
    QCOMPARE(layers->property("depth").toInt(), 2);
    QTRY_VERIFY(menu.item("trackFolderName")->property("activeFocus").toBool());
    QTest::keyClick(window, Qt::Key_Escape);
    QTRY_VERIFY(!menu.popupVisible("trackFolderNameDialog"));
    QCOMPARE(layers->property("depth").toInt(), 2);
    QVERIFY2(menu.chooseFolderAction("newTrackFolderAction"), "newTrackFolderAction after cancel");
    QTRY_VERIFY(menu.item("trackFolderName") && menu.item("trackFolderName")->isVisible());
    QTRY_VERIFY(menu.item("trackFolderName")->property("activeFocus").toBool());
    auto *tracksPage = menu.item("tracksPage");
    QVERIFY(tracksPage);
    QVERIFY(QMetaObject::invokeMethod(tracksPage, "closeRequested"));
    QTRY_COMPARE(layers->property("depth").toInt(), 1);
    QTRY_VERIFY(!menu.popupVisible("trackFolderNameDialog"));
    QVERIFY(menu.trigger("tracksAction"));
    QTRY_COMPARE(layers->property("depth").toInt(), 2);
    QVERIFY2(menu.chooseFolderAction("newTrackFolderAction"), "newTrackFolderAction after page reopen");
    QTRY_VERIFY(menu.item("trackFolderName") && menu.item("trackFolderName")->isVisible());
    QVERIFY(QMetaObject::invokeMethod(menu.item("tracksPage"), "closeRequested"));
    QTRY_COMPARE(layers->property("depth").toInt(), 1);
    QTRY_VERIFY(!menu.popupVisible("trackFolderNameDialog"));
    QVERIFY(menu.trigger("tracksAction"));
    QTRY_COMPARE(layers->property("depth").toInt(), 2);
    waitForLayers(window);
    QVERIFY(menu.tap("trackFolder-Trips"));
    QTRY_COMPARE(menu.item("tracksPage")->property("folder").toString(), QStringLiteral("Trips"));
    QVERIFY2(menu.chooseFolderAction("deleteTrackFolderAction"), "deleteTrackFolderAction before page pop");
    QTRY_VERIFY(menu.item("confirmTrackFolderDelete") && menu.item("confirmTrackFolderDelete")->isVisible());
    QCOMPARE(menu.deleteWarning(), QStringLiteral("Delete Trips and its contents, including 1 saved track?"));
    QVERIFY(QMetaObject::invokeMethod(menu.item("tracksPage"), "closeRequested"));
    QTRY_COMPARE(layers->property("depth").toInt(), 1);
    QTRY_VERIFY(!menu.popupVisible("deleteTrackFolderDialog"));
    QVERIFY(tracks.createFolder("Trips", "Winter"));
    QVERIFY(tracks.importGpx(QUrl::fromLocalFile(source), "Trips/Winter"));
    QVERIFY(menu.trigger("tracksAction"));
    QTRY_COMPARE(layers->property("depth").toInt(), 2);
    waitForLayers(window);
    QVERIFY(menu.tap("trackFolder-Trips"));
    QTRY_COMPARE(menu.item("tracksPage")->property("folder").toString(), QStringLiteral("Trips"));
    QVERIFY2(menu.chooseFolderAction("deleteTrackFolderAction"), "deleteTrackFolderAction after page reopen");
    QTRY_VERIFY(menu.item("confirmTrackFolderDelete") && menu.item("confirmTrackFolderDelete")->isVisible());
    QCOMPARE(menu.deleteWarning(), QStringLiteral("Delete Trips and its contents, including 2 saved tracks?"));
    QTest::keyClick(window, Qt::Key_Escape);
    QTRY_VERIFY(!menu.popupVisible("deleteTrackFolderDialog"));
    QVERIFY(tracks.removeFolder("Trips/Winter"));
    QCOMPARE(layers->property("depth").toInt(), 2);
    QVERIFY2(menu.chooseFolderAction("newTrackFolderAction"), "newTrackFolderAction");
    QTRY_VERIFY(menu.item("trackFolderName") && menu.item("trackFolderName")->isVisible());
    QTRY_VERIFY(menu.item("trackFolderName")->property("activeFocus").toBool());
    QVERIFY(menu.tap("trackFolderName"));
    menu.item("trackFolderName")->setProperty("text", QStringLiteral("../invalid"));
    QVERIFY(menu.tap("saveTrackFolder"));
    auto *folderError = menu.item("trackFolderError");
    QTRY_VERIFY(folderError && folderError->isVisible());
    QTRY_VERIFY(!tracks.error().isEmpty());
    auto *accessibleFolderError = QAccessible::queryAccessibleInterface(folderError);
    QVERIFY(accessibleFolderError);
    QCOMPARE(accessibleFolderError->role(), QAccessible::AlertMessage);
    QCOMPARE(accessibleFolderError->text(QAccessible::Name), tracks.error());
    menu.item("trackFolderName")->setProperty("text", QStringLiteral("Spring"));
    auto *nameDialog = window->findChild<QObject *>(QStringLiteral("trackFolderNameDialog"));
    QVERIFY(nameDialog);
    QSignalSpy nameDialogClosed(nameDialog, SIGNAL(closed()));
    QVERIFY(nameDialogClosed.isValid());
    QVERIFY(menu.tap("saveTrackFolder"));
    QTRY_COMPARE(nameDialogClosed.size(), 1);
    QTRY_VERIFY(menu.item("trackFolder-Trips/Spring") && menu.item("trackFolder-Trips/Spring")->isVisible());
    saveScreenshot(window, QStringLiteral("phone-track-folders.png"));
    QVERIFY2(menu.chooseFolderAction("renameTrackFolderAction"), "renameTrackFolderAction");
    QTRY_VERIFY(menu.item("trackFolderName") && menu.item("trackFolderName")->isVisible());
    QTRY_VERIFY(menu.item("trackFolderName")->property("activeFocus").toBool());
    QCOMPARE(menu.item("trackFolderName")->property("selectedText").toString(), QStringLiteral("Trips"));
    auto *reopenedFolderError = menu.item("trackFolderError");
    QVERIFY(reopenedFolderError);
    QVERIFY(!reopenedFolderError->isVisible());
    QVERIFY(reopenedFolderError->property("text").toString().isEmpty());
    QVERIFY(tracks.error().isEmpty());
    menu.item("trackFolderName")->setProperty("text", QStringLiteral("Journeys"));
    QVERIFY(menu.tap("saveTrackFolder"));
    QTRY_COMPARE(nameDialogClosed.size(), 2);
    QTRY_COMPARE(menu.item("tracksPage")->property("folder").toString(), QStringLiteral("Journeys"));
    QTRY_VERIFY(menu.item("trackFolder-Journeys/Spring") && menu.item("trackFolder-Journeys/Spring")->isVisible());
    QVERIFY(menu.tap("moveTrackToFolder"));
    QTRY_VERIFY(menu.item("trackFolderDestination") && menu.item("trackFolderDestination")->isVisible());
    const auto sourceTrack = directory.filePath(QStringLiteral("tracks/Journeys/River.gpx"));
    const auto parkedTrack = sourceTrack + QStringLiteral(".parked");
    QVERIFY(QFile::rename(sourceTrack, parkedTrack));
    QVERIFY(menu.tap("confirmTrackFolderMove"));
    auto *moveError = menu.item("trackFolderMoveError");
    QTRY_VERIFY(moveError && moveError->isVisible());
    auto *accessibleMoveError = QAccessible::queryAccessibleInterface(moveError);
    QVERIFY(accessibleMoveError);
    QCOMPARE(accessibleMoveError->role(), QAccessible::AlertMessage);
    QCOMPARE(accessibleMoveError->text(QAccessible::Name), tracks.error());
    QCOMPARE(tracks.fileName(0), QStringLiteral("Journeys/River.gpx"));
    QVERIFY(QFile::rename(parkedTrack, sourceTrack));
    QVERIFY(menu.tap("confirmTrackFolderMove"));
    QTRY_COMPARE(tracks.fileName(0), QStringLiteral("River.gpx"));
    QTRY_VERIFY(!menu.popupVisible("trackFolderPicker"));
    QTRY_VERIFY(menu.item("trackFiles")->property("atYBeginning").toBool());
    QVERIFY(menu.item("trackFolderStatistics") && !menu.item("trackFolderStatistics")->isVisible());
    saveScreenshot(window, QStringLiteral("phone-track-folder-after-move.png"));
    QVERIFY2(menu.chooseFolderAction("deleteTrackFolderAction"), "deleteTrackFolderAction");
    QTRY_VERIFY(menu.item("confirmTrackFolderDelete") && menu.item("confirmTrackFolderDelete")->isVisible());
    QCOMPARE(menu.deleteWarning(), QStringLiteral("Delete Journeys and its contents, including 0 saved tracks?"));
    saveScreenshot(window, QStringLiteral("phone-track-folder-delete.png"));
    QTest::keyClick(window, Qt::Key_Escape);
    QTRY_VERIFY(!menu.popupVisible("deleteTrackFolderDialog"));
    QVERIFY(tracks.folders().contains(QStringLiteral("Journeys")));
    QVERIFY2(menu.chooseFolderAction("deleteTrackFolderAction"), "deleteTrackFolderAction");
    QTRY_VERIFY(menu.item("confirmTrackFolderDelete") && menu.item("confirmTrackFolderDelete")->isVisible());
    const auto folderPath = directory.filePath(QStringLiteral("tracks/Journeys"));
    const auto parkedPath = directory.filePath(QStringLiteral("tracks/Journeys.parked"));
    QVERIFY(QDir().rename(folderPath, parkedPath));
    QVERIFY(menu.tap("confirmTrackFolderDelete"));
    auto *deleteError = menu.item("deleteTrackFolderError");
    QTRY_VERIFY(deleteError && deleteError->isVisible());
    auto *accessibleDeleteError = QAccessible::queryAccessibleInterface(deleteError);
    QVERIFY(accessibleDeleteError);
    QCOMPARE(accessibleDeleteError->role(), QAccessible::AlertMessage);
    QCOMPARE(accessibleDeleteError->text(QAccessible::Name), tracks.error());
    QVERIFY(tracks.folders().contains(QStringLiteral("Journeys")));
    QVERIFY(QDir().rename(parkedPath, folderPath));
    QVERIFY(menu.tap("confirmTrackFolderDelete"));
    QTRY_VERIFY(tracks.folders().isEmpty());
    QTRY_COMPARE(menu.item("tracksPage")->property("folder").toString(), QString());
    QCOMPARE(tracks.rowCount(), 1);

    QVERIFY(tracks.createFolder({}, QStringLiteral("Export")));
    QVERIFY(tracks.moveTrack(QStringLiteral("River.gpx"), QStringLiteral("Export")));
    QTRY_VERIFY(menu.item("trackFolder-Export") && menu.item("trackFolder-Export")->isVisible());
    QVERIFY(menu.tap("trackFolder-Export"));
    QTRY_COMPARE(menu.item("tracksPage")->property("folder").toString(), QStringLiteral("Export"));
    QVERIFY2(menu.chooseFolderAction("exportTrackFolderAction"), "exportTrackFolderAction");
    auto *exportPicker = window->findChild<QObject *>(QStringLiteral("exportSelectedTracksPicker"));
    QVERIFY(exportPicker);
    QTRY_VERIFY(exportPicker->property("visible").toBool());
    QCOMPARE(exportPicker->property("sourceFiles").toStringList(), QStringList{"Export/River.gpx"});
    QVERIFY(QMetaObject::invokeMethod(exportPicker, "reject"));
    QTRY_VERIFY(!exportPicker->property("visible").toBool());

}

namespace {
struct TrackSelectionWindow : TrackFolderControls
{
    QTemporaryDir directory;
    Favorites favorites{directory.filePath("favorites.gpx")};
    Tracks tracks{directory.filePath("tracks")};
    PlaceBackup backup{favorites, tracks};
    const QUrl source = QUrl::fromLocalFile(directory.filePath("River.gpx"));
    QQmlApplicationEngine engine;
    QQuickItem *page = nullptr;

    void open(bool withArchive);
    void moveAndDelete();
    void exportSelection();

    bool tap(const char *name) const
    {
        if (!QTest::qWaitFor([&] {
                const auto *control = item(name);
                return control && control->isVisible() && control->isEnabled()
                    && window->contentItem()->contains(sceneCenter(control));
            }))
            return false;
        window->grabWindow();
        const auto *control = item(name);
        if (!control || !control->isVisible() || !control->isEnabled()
            || !window->contentItem()->contains(sceneCenter(control)))
            return false;
        const auto position = sceneCenter(control);
        pressAndRelease(position);
        return true;
    }
};

void TrackSelectionWindow::open(bool withArchive)
{
    using namespace MapDownloadFixtures;
    QVERIFY(directory.isValid());
    QVERIFY(tracks.createFolder({}, "Trips"));
    QVERIFY(tracks.createFolder("Trips", "Spring"));
    QVERIFY(writeFile(source.toLocalFile(), waypointGroupGpx));
    QVERIFY(tracks.importGpx(source));
    QVERIFY(tracks.importGpx(source, "Trips/Spring"));
    if (withArchive) {
        QVERIFY(tracks.createFolder({}, "Archive"));
        QVERIFY(tracks.importGpx(source, "Archive"));
        QVERIFY(tracks.setShownFiles({"Archive/River.gpx"}));
    }

    window = loadMainWindow(engine, {{"width", 390}, {"height", 720},
                                    {"tracks", QVariant::fromValue(&tracks)},
                                    {"placeBackup", QVariant::fromValue(&backup)}},
                            MainWindowReady::Exposed);
    QVERIFY(window);
    QVERIFY(trigger("tracksAction"));
    QTRY_VERIFY(item("trackFolder-Trips") && item("trackFolder-Trips")->isVisible());
    waitForLayers(window);
    QTRY_VERIFY(item("trackFolder-Trips") && item("trackFolder-Trips")->isVisible()
                && item("trackFolder-Trips")->isEnabled());
    page = item("tracksPage");
    QVERIFY(page);
}

void TrackSelectionWindow::moveAndDelete()
{
    auto *folder = item("trackFolder-Trips");
    QVERIFY(folder && folder->isVisible() && folder->isEnabled());
    const auto position = sceneCenter(folder);
    QTest::touchEvent(window, touch).press(0, position, window);
    QTRY_VERIFY(page->property("selecting").toBool());
    QTest::touchEvent(window, touch).release(0, position, window);
    QTRY_COMPARE(page->property("selectionCount").toInt(), 1);
    QVERIFY(page->property("folder").toString().isEmpty());
    QVERIFY(item("selectTrackFolder-Trips")->property("checked").toBool());
    auto *accessibleFolder = QAccessible::queryAccessibleInterface(item("selectTrackFolder-Trips"));
    QVERIFY(accessibleFolder);
    QCOMPARE(accessibleFolder->role(), QAccessible::CheckBox);
    QCOMPARE(accessibleFolder->text(QAccessible::Name), QStringLiteral("Folder: Trips"));
    QVERIFY(accessibleFolder->state().checked);
    QVERIFY(!item("trackFolderStatistics")->isVisible());
    QVERIFY(item("selectedTracksOptions")->isEnabled());
    QVERIFY(tap("selectAllTracks"));
    QTRY_COMPARE(page->property("selectionCount").toInt(), 3);
    QVERIFY(item("selectAllTracks")->property("checked").toBool());
    QVERIFY(tap("selectAllTracks"));
    QTRY_COMPARE(page->property("selectionCount").toInt(), 0);
    QVERIFY(!accessibleFolder->state().checked);
    QVERIFY(tap("selectTrackFolder-Trips"));
    QVERIFY(tap("selectTrack-River.gpx"));
    QTRY_COMPARE(page->property("selectionCount").toInt(), 2);
    auto *trackCheck = item("selectTrack-River.gpx");
    QVERIFY(trackCheck);
    auto *accessibleTrack = QAccessible::queryAccessibleInterface(trackCheck);
    QVERIFY(accessibleTrack);
    QCOMPARE(accessibleTrack->role(), QAccessible::CheckBox);
    QCOMPARE(accessibleTrack->text(QAccessible::Name),
             QStringLiteral("Track: %1").arg(item("trackEntry")->property("name").toString()));
    QVERIFY(accessibleTrack->state().checked);
    QVERIFY(tap("selectTrack-River.gpx"));
    QTRY_VERIFY(!accessibleTrack->state().checked);
    QVERIFY(tap("selectTrack-River.gpx"));
    QTRY_VERIFY(accessibleTrack->state().checked);
    saveScreenshot(window, QStringLiteral("phone-track-selection.png"));
    QVERIFY(trigger("backFromTracksAction"));
    QTRY_VERIFY(!page->property("selecting").toBool());
    QCOMPARE(tracks.shownFiles(), QStringList{"Archive/River.gpx"});
    QVERIFY(trigger("selectTracksAction"));
    QTRY_VERIFY(page->property("selecting").toBool());
    QVERIFY(tap("selectTrackFolder-Trips"));
    QVERIFY(tap("showSelectedTracks"));
    QTRY_VERIFY(!page->property("selecting").toBool());
    QCOMPARE(tracks.shownFiles(), (QStringList{"Trips/Spring/River.gpx", "Archive/River.gpx"}));

    QVERIFY(trigger("selectTracksAction"));
    QTRY_VERIFY(page->property("selecting").toBool());
    QVERIFY(tap("selectTrackFolder-Trips"));
    QVERIFY(tap("selectTrack-River.gpx"));
    QTRY_COMPARE(page->property("selectionCount").toInt(), 2);
    auto *menu = window->findChild<QObject *>(QStringLiteral("selectedTracksMenu"));
    QVERIFY(menu);
    QVERIFY(tap("selectedTracksOptions"));
    QTRY_VERIFY(menu->property("visible").toBool());
    QTRY_VERIFY(item("moveSelectedTracks") && item("moveSelectedTracks")->isVisible());
    QVERIFY(tap("moveSelectedTracks"));
    QTRY_VERIFY(!menu->property("visible").toBool());
    auto *destination = item("trackFolderDestination");
    QTRY_VERIFY(destination && destination->isVisible());
    QCOMPARE(destination->property("count").toInt(), 2);
    QVERIFY(destination->setProperty("currentIndex", 1));
    QCOMPARE(destination->property("currentValue").toString(), QStringLiteral("Archive"));
    QVERIFY(tap("confirmTrackFolderMove"));
    QTRY_VERIFY(item("duplicateTrackMove") && item("duplicateTrackMove")->isVisible());
    saveScreenshot(window, QStringLiteral("phone-track-move-conflict.png"));
    auto *folderPicker = window->findChild<QObject *>(QStringLiteral("trackFolderPicker"));
    QVERIFY(folderPicker);
    QVERIFY(tap("duplicateTrackMove"));
    QTRY_VERIFY(!folderPicker->property("visible").toBool());
    QTRY_VERIFY(!page->property("selecting").toBool());
    QVERIFY(tracks.folders().contains(QStringLiteral("Archive/Trips/Spring")));
    QVERIFY(tracks.rowForFile(QStringLiteral("Archive/River (2).gpx")) >= 0);
    QVERIFY(tracks.rowForFile(QStringLiteral("River.gpx")) < 0);
    QVERIFY(tracks.rowForFile(QStringLiteral("Archive/River.gpx")) >= 0);

    QVERIFY(tracks.importGpx(source));
    QVERIFY(trigger("selectTracksAction"));
    QTRY_VERIFY(page->property("selecting").toBool());
    auto *files = item("trackFiles");
    QVERIFY(files && QMetaObject::invokeMethod(files, "forceLayout"));
    QVERIFY(QMetaObject::invokeMethod(files, "positionViewAtBeginning"));
    QVERIFY(tap("selectTrackFolder-Archive"));
    QVERIFY(tap("selectTrack-River.gpx"));
    QTRY_COMPARE(page->property("selectionCount").toInt(), 2);
    QVERIFY(tap("selectedTracksOptions"));
    QTRY_VERIFY(item("deleteSelectedTracks") && item("deleteSelectedTracks")->isVisible());
    QVERIFY(tap("deleteSelectedTracks"));
    QTRY_VERIFY(item("confirmDeleteSelectedTracks") && item("confirmDeleteSelectedTracks")->isVisible());
    QTRY_VERIFY(item("deleteSelectedTracksConfirmationText"));
    QCOMPARE(item("deleteSelectedTracksConfirmationText")->property("text").toString(),
             QStringLiteral("You are about to delete 2 item(s). Continue?"));
    saveScreenshot(window, QStringLiteral("phone-track-delete-selected.png"));
    QVERIFY(tap("confirmDeleteSelectedTracks"));
    QTRY_VERIFY(!page->property("selecting").toBool());
    QVERIFY(tracks.folders().isEmpty());
    QCOMPARE(tracks.rowCount(), 0);
}

void TrackSelectionWindow::exportSelection()
{
    auto *files = item("trackFiles");
    QVERIFY(files);
    QVERIFY(trigger("selectTracksAction"));
    QTRY_VERIFY(page->property("selecting").toBool());
    QVERIFY(QMetaObject::invokeMethod(files, "forceLayout"));
    QVERIFY(QMetaObject::invokeMethod(files, "positionViewAtBeginning"));
    QVERIFY(tap("selectTrackFolder-Trips"));
    QVERIFY(tap("selectTrack-River.gpx"));
    QTRY_COMPARE(page->property("selectionCount").toInt(), 2);
    QVERIFY(tap("selectedTracksOptions"));
    auto *menu = window->findChild<QObject *>(QStringLiteral("selectedTracksMenu"));
    QVERIFY(menu);
    QTRY_VERIFY(menu->property("visible").toBool());
    auto *exportPicker = window->findChild<QObject *>(QStringLiteral("exportSelectedTracksPicker"));
    QVERIFY(exportPicker);
    QQmlContext exportContext(engine.rootContext());
    exportContext.setContextProperty(QStringLiteral("testPage"), const_cast<QQuickItem *>(page));
    exportContext.setContextProperty(QStringLiteral("testPicker"), exportPicker);
    QQmlExpression connectChange(&exportContext, nullptr, QStringLiteral(
        "(function() { const replace = function() { testPage.selection = "
        "{ tracks: [], folders: ['Trips'], groups: [] }; }; "
        "testPicker.sourceFilesChanged.connect(replace); return replace; })()"));
    const auto replace = connectChange.evaluate().value<QJSValue>();
    QVERIFY2(!connectChange.hasError(), qPrintable(connectChange.error().toString()));
    QVERIFY(replace.isCallable());
    exportContext.setContextProperty(QStringLiteral("replaceSelection"), QVariant::fromValue(replace));
    QVERIFY(tap("exportSelectedTracks"));
    QTRY_VERIFY(exportPicker->property("visible").toBool());
    QCOMPARE(page->property("selectionCount").toInt(), 1);
    const auto snapshot = exportPicker->property("selectionSnapshot").value<QJSValue>();
    const auto currentSelection = page->property("selection").value<QJSValue>();
    QVERIFY(snapshot.isObject());
    QVERIFY(currentSelection.isObject());
    QVERIFY(snapshot.strictlyEquals(currentSelection));
    QCOMPARE(exportPicker->property("sourceFiles").toStringList(),
             (QStringList{"River.gpx", "Trips/Spring/River.gpx"}));
    QQmlExpression disconnectChange(&exportContext, nullptr,
                                    QStringLiteral("testPicker.sourceFilesChanged.disconnect(replaceSelection)"));
    disconnectChange.evaluate();
    QVERIFY2(!disconnectChange.hasError(), qPrintable(disconnectChange.error().toString()));
    const auto target = QUrl::fromLocalFile(directory.filePath(QStringLiteral("selection.osf")));
    QVERIFY(exportPicker->setProperty("selectedFile", target));
    bool exportNotified = false;
    bool snapshotReset = false;
    const auto exportConnection = QObject::connect(&backup, &PlaceBackup::resultChanged, window, [&] {
        exportNotified = true;
        snapshotReset = exportPicker->setProperty("selectionSnapshot", QVariant());
    });
    QVERIFY(QMetaObject::invokeMethod(exportPicker, "accepted"));
    QObject::disconnect(exportConnection);
    QVERIFY(exportNotified);
    QVERIFY(snapshotReset);
    QVERIFY2(backup.error().isEmpty(), qPrintable(backup.error()));
    QVERIFY(QFile::exists(target.toLocalFile()));
    QVERIFY(page->property("selecting").toBool());
    QCOMPARE(page->property("selectionCount").toInt(), 1);
    const auto selectedSource = directory.filePath(QStringLiteral("tracks/River.gpx"));
    const auto parkedSource = selectedSource + QStringLiteral(".parked");
    QVERIFY(QFile::rename(selectedSource, parkedSource));
    PlaceBackup replacement(favorites, tracks);
    bool replacedOnFailure = false;
    const auto failureConnection = QObject::connect(&backup, &PlaceBackup::resultChanged, window, [&] {
        replacedOnFailure = !backup.error().isEmpty()
            && page->setProperty("placeBackup", QVariant::fromValue(&replacement));
    });
    QVERIFY(QMetaObject::invokeMethod(exportPicker, "accepted"));
    QObject::disconnect(failureConnection);
    QVERIFY(QFile::rename(parkedSource, selectedSource));
    QVERIFY(replacedOnFailure);
    QCOMPARE(page->property("placeBackup").value<PlaceBackup *>(), &replacement);
    QVERIFY(replacement.error().isEmpty());
    QVERIFY(!backup.error().isEmpty());
    QCOMPARE(page->property("selectionError").toString(), backup.error());
    QVERIFY(page->property("selecting").toBool());
    QCOMPARE(page->property("selectionCount").toInt(), 1);
    QVERIFY(QMetaObject::invokeMethod(exportPicker, "reject"));
    QTRY_VERIFY(!exportPicker->property("visible").toBool());

}
}

void MapViewTest::selectsTracksAndFoldersWithTouch()
{
    TrackSelectionWindow selection;
    selection.open(true);
    if (!QTest::currentTestFailed())
        selection.moveAndDelete();
}

void TrackBackupExportTest::preservesSelectionDuringPickerReentry()
{
    TrackSelectionWindow selection;
    selection.open(false);
    if (!QTest::currentTestFailed())
        selection.exportSelection();
}
