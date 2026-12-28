#include "MapViewTest.h"
#include "mapview/tracks/TrackBackupExportTest.h"
#include "mapview/TestSupport.h"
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
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                           {QStringLiteral("tracks"), QVariant::fromValue(&tracks)},
                                           {QStringLiteral("placeBackup"), QVariant::fromValue(&backup)}},
                                  MainWindowReady::Exposed);
    QVERIFY(window);
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    const auto trigger = [window](const char *name) {
        auto *action = window->findChild<QObject *>(QString::fromLatin1(name));
        return action && QMetaObject::invokeMethod(action, "trigger");
    };
    auto *touch = QTest::createTouchDevice();
    const auto tap = [window, touch, &item](const char *name) {
        auto *control = item(name);
        if (!control || !control->isVisible() || !control->isEnabled())
            return false;
        const auto position = sceneCenter(control);
        QTest::touchEvent(window, touch).press(0, position, window);
        QTest::touchEvent(window, touch).release(0, position, window);
        return true;
    };
    QVERIFY(trigger("tracksAction"));
    QTRY_VERIFY(item("trackFolder-Trips") && item("trackFolder-Trips")->isVisible());
    waitForLayers(window);
    QVERIFY(tap("trackFolder-Trips"));
    QTRY_COMPARE(item("tracksPage")->property("folder").toString(), QStringLiteral("Trips"));
    QTRY_VERIFY(item("trackEntry") && item("trackEntry")->isVisible());
    QTRY_VERIFY(item("trackFolderStatistics") && item("trackFolderStatistics")->isVisible());
    QVERIFY(item("trackFolderStatistics")->property("text").toString().contains("Tracks: 1"));
    saveScreenshot(window, QStringLiteral("phone-track-folder-statistics.png"));
    const auto popupVisible = [window](const char *name) {
        const auto *popup = window->findChild<QObject *>(QString::fromLatin1(name));
        return popup && popup->property("visible").toBool();
    };
    const auto chooseFolderAction = [window, &item, &tap, &popupVisible](const char *name) {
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
    };
    auto *stack = window->property("pageStack").value<QObject *>();
    QVERIFY(stack);
    auto *layers = stack->property("layers").value<QObject *>();
    QVERIFY(layers);
    QVERIFY2(chooseFolderAction("newTrackFolderAction"), "newTrackFolderAction before page pop");
    QTRY_VERIFY(item("trackFolderName") && item("trackFolderName")->isVisible());
    QCOMPARE(layers->property("depth").toInt(), 2);
    QTRY_VERIFY(item("trackFolderName")->property("activeFocus").toBool());
    QTest::keyClick(window, Qt::Key_Escape);
    QTRY_VERIFY(!popupVisible("trackFolderNameDialog"));
    QCOMPARE(layers->property("depth").toInt(), 2);
    QVERIFY2(chooseFolderAction("newTrackFolderAction"), "newTrackFolderAction after cancel");
    QTRY_VERIFY(item("trackFolderName") && item("trackFolderName")->isVisible());
    QTRY_VERIFY(item("trackFolderName")->property("activeFocus").toBool());
    auto *tracksPage = item("tracksPage");
    QVERIFY(tracksPage);
    QVERIFY(QMetaObject::invokeMethod(tracksPage, "closeRequested"));
    QTRY_COMPARE(layers->property("depth").toInt(), 1);
    QTRY_VERIFY(!popupVisible("trackFolderNameDialog"));
    QVERIFY(trigger("tracksAction"));
    QTRY_COMPARE(layers->property("depth").toInt(), 2);
    QVERIFY2(chooseFolderAction("newTrackFolderAction"), "newTrackFolderAction after page reopen");
    QTRY_VERIFY(item("trackFolderName") && item("trackFolderName")->isVisible());
    QVERIFY(QMetaObject::invokeMethod(item("tracksPage"), "closeRequested"));
    QTRY_COMPARE(layers->property("depth").toInt(), 1);
    QTRY_VERIFY(!popupVisible("trackFolderNameDialog"));
    QVERIFY(trigger("tracksAction"));
    QTRY_COMPARE(layers->property("depth").toInt(), 2);
    waitForLayers(window);
    QVERIFY(tap("trackFolder-Trips"));
    QTRY_COMPARE(item("tracksPage")->property("folder").toString(), QStringLiteral("Trips"));
    QVERIFY2(chooseFolderAction("deleteTrackFolderAction"), "deleteTrackFolderAction before page pop");
    QTRY_VERIFY(item("confirmTrackFolderDelete") && item("confirmTrackFolderDelete")->isVisible());
    QVERIFY(QMetaObject::invokeMethod(item("tracksPage"), "closeRequested"));
    QTRY_COMPARE(layers->property("depth").toInt(), 1);
    QTRY_VERIFY(!popupVisible("deleteTrackFolderDialog"));
    QVERIFY(trigger("tracksAction"));
    QTRY_COMPARE(layers->property("depth").toInt(), 2);
    waitForLayers(window);
    QVERIFY(tap("trackFolder-Trips"));
    QTRY_COMPARE(item("tracksPage")->property("folder").toString(), QStringLiteral("Trips"));
    QVERIFY2(chooseFolderAction("deleteTrackFolderAction"), "deleteTrackFolderAction after page reopen");
    QTRY_VERIFY(item("confirmTrackFolderDelete") && item("confirmTrackFolderDelete")->isVisible());
    QTest::keyClick(window, Qt::Key_Escape);
    QTRY_VERIFY(!popupVisible("deleteTrackFolderDialog"));
    QCOMPARE(layers->property("depth").toInt(), 2);
    QVERIFY2(chooseFolderAction("newTrackFolderAction"), "newTrackFolderAction");
    QTRY_VERIFY(item("trackFolderName") && item("trackFolderName")->isVisible());
    QTRY_VERIFY(item("trackFolderName")->property("activeFocus").toBool());
    QVERIFY(tap("trackFolderName"));
    item("trackFolderName")->setProperty("text", QStringLiteral("../invalid"));
    QVERIFY(tap("saveTrackFolder"));
    auto *folderError = item("trackFolderError");
    QTRY_VERIFY(folderError && folderError->isVisible());
    QTRY_VERIFY(!tracks.error().isEmpty());
    auto *accessibleFolderError = QAccessible::queryAccessibleInterface(folderError);
    QVERIFY(accessibleFolderError);
    QCOMPARE(accessibleFolderError->role(), QAccessible::AlertMessage);
    QCOMPARE(accessibleFolderError->text(QAccessible::Name), tracks.error());
    item("trackFolderName")->setProperty("text", QStringLiteral("Spring"));
    auto *nameDialog = window->findChild<QObject *>(QStringLiteral("trackFolderNameDialog"));
    QVERIFY(nameDialog);
    QSignalSpy nameDialogClosed(nameDialog, SIGNAL(closed()));
    QVERIFY(nameDialogClosed.isValid());
    QVERIFY(tap("saveTrackFolder"));
    QTRY_COMPARE(nameDialogClosed.size(), 1);
    QTRY_VERIFY(item("trackFolder-Trips/Spring") && item("trackFolder-Trips/Spring")->isVisible());
    saveScreenshot(window, QStringLiteral("phone-track-folders.png"));
    QVERIFY2(chooseFolderAction("renameTrackFolderAction"), "renameTrackFolderAction");
    QTRY_VERIFY(item("trackFolderName") && item("trackFolderName")->isVisible());
    QTRY_VERIFY(item("trackFolderName")->property("activeFocus").toBool());
    QCOMPARE(item("trackFolderName")->property("selectedText").toString(), QStringLiteral("Trips"));
    auto *reopenedFolderError = item("trackFolderError");
    QVERIFY(reopenedFolderError);
    QVERIFY(!reopenedFolderError->isVisible());
    QVERIFY(reopenedFolderError->property("text").toString().isEmpty());
    QVERIFY(tracks.error().isEmpty());
    item("trackFolderName")->setProperty("text", QStringLiteral("Journeys"));
    QVERIFY(tap("saveTrackFolder"));
    QTRY_COMPARE(nameDialogClosed.size(), 2);
    QTRY_COMPARE(item("tracksPage")->property("folder").toString(), QStringLiteral("Journeys"));
    QTRY_VERIFY(item("trackFolder-Journeys/Spring") && item("trackFolder-Journeys/Spring")->isVisible());
    QVERIFY(tap("moveTrackToFolder"));
    QTRY_VERIFY(item("trackFolderDestination") && item("trackFolderDestination")->isVisible());
    const auto sourceTrack = directory.filePath(QStringLiteral("tracks/Journeys/River.gpx"));
    const auto parkedTrack = sourceTrack + QStringLiteral(".parked");
    QVERIFY(QFile::rename(sourceTrack, parkedTrack));
    QVERIFY(tap("confirmTrackFolderMove"));
    auto *moveError = item("trackFolderMoveError");
    QTRY_VERIFY(moveError && moveError->isVisible());
    auto *accessibleMoveError = QAccessible::queryAccessibleInterface(moveError);
    QVERIFY(accessibleMoveError);
    QCOMPARE(accessibleMoveError->role(), QAccessible::AlertMessage);
    QCOMPARE(accessibleMoveError->text(QAccessible::Name), tracks.error());
    QCOMPARE(tracks.fileName(0), QStringLiteral("Journeys/River.gpx"));
    QVERIFY(QFile::rename(parkedTrack, sourceTrack));
    QVERIFY(tap("confirmTrackFolderMove"));
    QTRY_COMPARE(tracks.fileName(0), QStringLiteral("River.gpx"));
    QTRY_VERIFY(!popupVisible("trackFolderPicker"));
    QTRY_VERIFY(item("trackFiles")->property("atYBeginning").toBool());
    QVERIFY(item("trackFolderStatistics") && !item("trackFolderStatistics")->isVisible());
    saveScreenshot(window, QStringLiteral("phone-track-folder-after-move.png"));
    QVERIFY2(chooseFolderAction("deleteTrackFolderAction"), "deleteTrackFolderAction");
    QTRY_VERIFY(item("confirmTrackFolderDelete") && item("confirmTrackFolderDelete")->isVisible());
    saveScreenshot(window, QStringLiteral("phone-track-folder-delete.png"));
    QTest::keyClick(window, Qt::Key_Escape);
    QTRY_VERIFY(!popupVisible("deleteTrackFolderDialog"));
    QVERIFY(tracks.folders().contains(QStringLiteral("Journeys")));
    QVERIFY2(chooseFolderAction("deleteTrackFolderAction"), "deleteTrackFolderAction");
    QTRY_VERIFY(item("confirmTrackFolderDelete") && item("confirmTrackFolderDelete")->isVisible());
    const auto folderPath = directory.filePath(QStringLiteral("tracks/Journeys"));
    const auto parkedPath = directory.filePath(QStringLiteral("tracks/Journeys.parked"));
    QVERIFY(QDir().rename(folderPath, parkedPath));
    QVERIFY(tap("confirmTrackFolderDelete"));
    auto *deleteError = item("deleteTrackFolderError");
    QTRY_VERIFY(deleteError && deleteError->isVisible());
    auto *accessibleDeleteError = QAccessible::queryAccessibleInterface(deleteError);
    QVERIFY(accessibleDeleteError);
    QCOMPARE(accessibleDeleteError->role(), QAccessible::AlertMessage);
    QCOMPARE(accessibleDeleteError->text(QAccessible::Name), tracks.error());
    QVERIFY(tracks.folders().contains(QStringLiteral("Journeys")));
    QVERIFY(QDir().rename(parkedPath, folderPath));
    QVERIFY(tap("confirmTrackFolderDelete"));
    QTRY_VERIFY(tracks.folders().isEmpty());
    QTRY_COMPARE(item("tracksPage")->property("folder").toString(), QString());
    QCOMPARE(tracks.rowCount(), 1);

    QVERIFY(tracks.createFolder({}, QStringLiteral("Export")));
    QVERIFY(tracks.moveTrack(QStringLiteral("River.gpx"), QStringLiteral("Export")));
    QTRY_VERIFY(item("trackFolder-Export") && item("trackFolder-Export")->isVisible());
    QVERIFY(tap("trackFolder-Export"));
    QTRY_COMPARE(item("tracksPage")->property("folder").toString(), QStringLiteral("Export"));
    QVERIFY2(chooseFolderAction("exportTrackFolderAction"), "exportTrackFolderAction");
    auto *exportPicker = window->findChild<QObject *>(QStringLiteral("exportSelectedTracksPicker"));
    QVERIFY(exportPicker);
    QTRY_VERIFY(exportPicker->property("visible").toBool());
    QCOMPARE(exportPicker->property("sourceFiles").toStringList(), QStringList{"Export/River.gpx"});
    QVERIFY(QMetaObject::invokeMethod(exportPicker, "reject"));
    QTRY_VERIFY(!exportPicker->property("visible").toBool());

}

namespace {
struct TrackSelectionWindow
{
    QTemporaryDir directory;
    Favorites favorites{directory.filePath("favorites.gpx")};
    Tracks tracks{directory.filePath("tracks")};
    PlaceBackup backup{favorites, tracks};
    const QUrl source = QUrl::fromLocalFile(directory.filePath("River.gpx"));
    QQmlApplicationEngine engine;
    QQuickWindow *window = nullptr;
    QQuickItem *page = nullptr;
    QPointingDevice *touch = QTest::createTouchDevice();

    void open(bool withArchive);
    void moveAndDelete();
    void exportSelection();

    QQuickItem *item(const char *name) const
    {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    }

    bool trigger(const char *name) const
    {
        auto *action = window->findChild<QObject *>(QString::fromLatin1(name));
        return action && QMetaObject::invokeMethod(action, "trigger");
    }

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
        QTest::touchEvent(window, touch).press(0, position, window);
        QTest::touchEvent(window, touch).release(0, position, window);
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
