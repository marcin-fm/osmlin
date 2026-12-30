#include <OsmAndCore/QtExtensions.h>

#include "MapViewTest.h"
#include "backup/PlaceBackup.h"
#include "mapview/CheckedTouch.h"
#include "mapview/MainWindow.h"
#include "mapview/TestSupport.h"
#include "places/Favorites.h"
#include "tracks/Tracks.h"

#include <QAccessible>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QScopeGuard>
#include <QQmlApplicationEngine>
#include <QPointer>
#include <QQuickWindow>
#include <QTemporaryDir>
#include <QtTest>
#include <QUrl>

using namespace MapViewTestSupport;

void MapViewTest::navigatesBackupCategoriesWithKeyboard_data()
{
    QTest::addColumn<int>("width");
    QTest::addColumn<int>("height");
    QTest::newRow("phone") << 360 << 580;
    QTest::newRow("desktop") << 1090 << 710;
}

void MapViewTest::navigatesBackupCategoriesWithKeyboard()
{
    QFETCH(int, width);
    QFETCH(int, height);
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    Favorites favorites(directory.filePath(QStringLiteral("favorites.gpx")));
    Tracks tracks(directory.filePath(QStringLiteral("tracks")));
    PlaceBackup backup(favorites, tracks);
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("placeBackup"), QVariant::fromValue(&backup)},
                                           {QStringLiteral("width"), width}, {QStringLiteral("height"), height}},
                                  MainWindowReady::Exposed);
    QVERIFY(window);
    auto *dialog = window->findChild<QObject *>(QStringLiteral("placeBackupDialog"));
    QVERIFY(dialog && QMetaObject::invokeMethod(dialog, "openManual"));
    QTRY_VERIFY(dialog->property("opened").toBool());
    auto *heading = sceneItem(window->contentItem(), QStringLiteral("backupPlacesGroup"));
    auto *selection = sceneItem(window->contentItem(), QStringLiteral("backupPlacesGroupSelection"));
    auto *category = sceneItem(window->contentItem(), QStringLiteral("backupFavorites"));
    auto *close = sceneItem(window->contentItem(), QStringLiteral("placeBackupDialogClose"));
    QVERIFY(heading && selection && category && close);
    close->forceActiveFocus();
    bool reachedHeading = false;
    bool reachedSelection = false;
    for (int i = 0; i < 32; ++i) {
        QTest::keyClick(window, Qt::Key_Tab);
        reachedHeading |= heading->hasActiveFocus();
        reachedSelection |= selection->hasActiveFocus();
    }
    QVERIFY(reachedHeading);
    QVERIFY(reachedSelection);
    bool reverseHeading = false;
    bool reverseSelection = false;
    for (int i = 0; i < 32; ++i) {
        QTest::keyClick(window, Qt::Key_Backtab, Qt::ShiftModifier);
        reverseHeading |= heading->hasActiveFocus();
        reverseSelection |= selection->hasActiveFocus();
    }
    QVERIFY(reverseHeading);
    QVERIFY(reverseSelection);
    heading->forceActiveFocus();
    const bool expanded = category->isVisible();
    QTest::keyClick(window, Qt::Key_Space);
    QTRY_COMPARE(category->isVisible(), !expanded);
    if (expanded) {
        QTest::keyClick(window, Qt::Key_Space);
        QTRY_VERIFY(category->isVisible());
    }
    bool reachedCategory = false;
    for (int i = 0; i < 32; ++i) {
        QTest::keyClick(window, Qt::Key_Tab);
        reachedCategory |= category->hasActiveFocus();
    }
    QVERIFY(reachedCategory);
    category->forceActiveFocus();
    const auto checked = category->property("checked").toBool();
    QTest::keyClick(window, Qt::Key_Space);
    QTRY_COMPARE(category->property("checked").toBool(), !checked);
    revealControl(selection);
    auto *touch = QTest::createTouchDevice();
    const auto state = selection->property("checkState").toInt();
    QVERIFY(CheckedTouch::tapControl(window, touch, selection));
    QTRY_VERIFY(selection->property("checkState").toInt() != state);
}

static void checkBackupGroupEdges(bool rtl, int height)
{
    const auto oldDirection = QGuiApplication::layoutDirection();
    const auto restore = qScopeGuard([oldDirection] { QGuiApplication::setLayoutDirection(oldDirection); });
    QGuiApplication::setLayoutDirection(rtl ? Qt::RightToLeft : Qt::LeftToRight);
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    Favorites favorites(directory.filePath(QStringLiteral("favorites.gpx")));
    Tracks tracks(directory.filePath(QStringLiteral("tracks")));
    PlaceBackup backup(favorites, tracks);
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("placeBackup"), QVariant::fromValue(&backup)},
                                           {QStringLiteral("width"), 960}, {QStringLiteral("height"), height}});
    QVERIFY(window);
    auto *dialog = window->findChild<QObject *>(QStringLiteral("placeBackupDialog"));
    QVERIFY(dialog);
    QVERIFY(QMetaObject::invokeMethod(dialog, "openManual"));
    QTRY_VERIFY(dialog->property("opened").toBool());
    waitForLayers(window);
    auto *heading = sceneItem(window->contentItem(), QStringLiteral("backupPlacesGroup"));
    auto *selection = sceneItem(window->contentItem(), QStringLiteral("backupPlacesGroupSelection"));
    auto *category = sceneItem(window->contentItem(), QStringLiteral("backupFavorites"));
    QVERIFY(heading && selection && category);
    revealControl(selection);
    QTRY_VERIFY(selection->isVisible());
    auto *bar = qobject_cast<QQuickItem *>(dialog->property("verticalScrollBar").value<QObject *>());
    QVERIFY(bar);
    qInfo() << "Backup edge geometry" << "Qt" << qVersion() << "rtl" << rtl << "height" << height
            << "selection" << selection->mapToScene(QPointF(0, 0)) << selection->size()
            << "heading" << heading->mapToScene(QPointF(0, 0)) << heading->size()
            << "scrollbar" << bar->mapToScene(QPointF(0, 0)) << bar->size()
            << "visible" << bar->isVisible();
    QCOMPARE(sceneCenter(selection).x() < sceneCenter(heading).x(), rtl);
    if (bar->isVisible()) {
        const auto barLeft = bar->mapToScene(QPointF(0, 0)).x();
        const auto selectionLeft = selection->mapToScene(QPointF(0, 0)).x();
        QVERIFY2(selectionLeft >= barLeft + bar->width()
                     || selectionLeft + selection->width() <= barLeft,
                 "Scrollbar overlaps the selection target");
        const auto headingLeft = heading->mapToScene(QPointF(0, 0)).x();
        QVERIFY2(headingLeft >= barLeft + bar->width()
                     || headingLeft + heading->width() <= barLeft,
                 "Scrollbar overlaps the heading target");
    }
    const bool expanded = category->isVisible();
    auto *touch = QTest::createTouchDevice();
    QCOMPARE(selection->property("checkState").toInt(), int(Qt::Checked));
    window->grabWindow();
    QTest::qWait(300);
    saveScreenshot(window, QStringLiteral("backup-edge-before.png"));
    const auto tapEdge = [window, touch, selection](qreal x) {
        const auto point = selection->mapToScene(QPointF(x, selection->height() / 2)).toPoint();
        QTest::touchEvent(window, touch).press(0, point, window);
        QTest::qWait(80);
        QTest::touchEvent(window, touch).release(0, point, window);
    };
    tapEdge(3);
    QTRY_COMPARE(selection->property("checkState").toInt(), int(Qt::Unchecked));
    QCOMPARE(category->isVisible(), expanded);
    tapEdge(selection->width() - 3);
    QTRY_COMPARE(selection->property("checkState").toInt(), int(Qt::Checked));
    QCOMPARE(category->isVisible(), expanded);
    QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, sceneCenter(selection));
    QTRY_COMPARE(selection->property("checkState").toInt(), int(Qt::Unchecked));
    QCOMPARE(category->isVisible(), expanded);
    QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, sceneCenter(selection));
    QTRY_COMPARE(selection->property("checkState").toInt(), int(Qt::Checked));
    QCOMPARE(category->isVisible(), expanded);
    if (!expanded) {
        QVERIFY(CheckedTouch::tapControl(window, touch, heading));
        QTRY_VERIFY(category->isVisible());
    }
    auto *pane = dialog->property("contentItem").value<QQuickItem *>();
    QVERIFY(pane);
    auto *flick = pane->property("contentItem").value<QQuickItem *>();
    QVERIFY(flick);
    auto *last = sceneItem(window->contentItem(), QStringLiteral("backupSmartFolders"));
    QVERIFY(last);
    for (int attempt = 0; attempt < 8 && !flick->property("atYEnd").toBool(); ++attempt) {
        const auto start = flick->mapToScene(QPointF(flick->width() / 2, flick->height() * 0.8)).toPoint();
        const auto end = flick->mapToScene(QPointF(flick->width() / 2, flick->height() * 0.3)).toPoint();
        auto sequence = QTest::touchEvent(window, touch);
        sequence.press(0, start, window).commit();
        for (int i = 1; i <= 12; ++i) {
            QTest::qWait(20);
            sequence.move(0, start + (end - start) * i / 12, window).commit();
        }
        sequence.release(0, end, window).commit();
        QTest::qWait(250);
    }
    QTRY_VERIFY(flick->property("atYEnd").toBool());
    QCOMPARE(selection->property("checkState").toInt(), int(Qt::Checked));
    QVERIFY(flick->contains(flick->mapFromScene(last->mapToScene(last->boundingRect().center()))));
    QVERIFY(CheckedTouch::tapControl(window, touch, last));
    QTRY_VERIFY(!last->property("checked").toBool());
    QTRY_COMPARE(selection->property("checkState").toInt(), int(Qt::PartiallyChecked));
    revealControl(selection);
    selection->forceActiveFocus();
    QTRY_VERIFY(selection->hasActiveFocus());
    QTest::keyClick(window, Qt::Key_Space);
    QTRY_COMPARE(selection->property("checkState").toInt(), int(Qt::Checked));
    QVERIFY(last->property("checked").toBool());
    QTest::keyClick(window, Qt::Key_Space);
    QTRY_COMPARE(selection->property("checkState").toInt(), int(Qt::Unchecked));
    QVERIFY(!last->property("checked").toBool());
    QTest::keyClick(window, Qt::Key_Space);
    QTRY_COMPARE(selection->property("checkState").toInt(), int(Qt::Checked));
    QVERIFY(last->property("checked").toBool());
}

void MapViewTest::opensPlaceBackupWithTouch_data()
{
    QTest::addColumn<bool>("import");
    QTest::newRow("export") << false;
    QTest::newRow("import") << true;
}

static void exportExternalArchive(Favorites &source, PlaceBackup &exporter,
                                  const QTemporaryDir &directory, const QString &path)
{
    QVERIFY(source.add(QStringLiteral("River walk"), QStringLiteral("Walks"), {24.15, 56.93}));
    const auto original = directory.filePath(QStringLiteral("source.osf"));
    QVERIFY(exporter.exportArchive(QUrl::fromLocalFile(original)));
    QVERIFY(QFile::rename(original, path));
}

void MapViewTest::importsExternalBackupWithTouch()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    Favorites source(directory.filePath(QStringLiteral("source.gpx")));
    Favorites favorites(directory.filePath(QStringLiteral("favorites.gpx")));
    Tracks tracks(directory.filePath(QStringLiteral("tracks")));
    PlaceBackup exporter(source, tracks);
    PlaceBackup backup(favorites, tracks);
    const auto path = directory.filePath(QStringLiteral("River # walk.OSF.ZIP"));

    exportExternalArchive(source, exporter, directory, path);
    if (QTest::currentTestFailed())
        return;
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("placeBackup"), QVariant::fromValue(&backup)},
                                           {QStringLiteral("width"), 390}, {QStringLiteral("height"), 720}});
    QVERIFY(window);
    auto *dialog = window->findChild<QObject *>(QStringLiteral("placeBackupDialog"));
    QVERIFY(dialog);
    const auto openBackup = [window](const QString &filePath) {
        return QMetaObject::invokeMethod(window, "openExternalBackup",
            Q_ARG(QVariant, QVariant(QUrl::fromLocalFile(filePath))),
            Q_ARG(QVariant, QVariant(QFileInfo(filePath).fileName())));
    };
    QVERIFY(openBackup(path));
    QTRY_VERIFY(dialog->property("opened").toBool());
    auto *description = sceneItem(window->contentItem(), QStringLiteral("backupFileDescription"));
    QVERIFY(description);
    QVERIFY(description->property("text").toString().contains(QStringLiteral("River # walk.OSF.ZIP")));
    QCOMPARE(favorites.rowCount(), 0);
    QVERIFY(QMetaObject::invokeMethod(dialog, "close"));
    QTRY_VERIFY(!dialog->property("visible").toBool());
    QVERIFY(dialog->property("externalName").toString().isEmpty());
    QCOMPARE(favorites.rowCount(), 0);

    auto *touch = QTest::createTouchDevice();
    const auto tapImport = [window, touch] {
        auto *button = sceneItem(window->contentItem(), QStringLiteral("importPlaceBackup"));
        return button && button->isEnabled() && CheckedTouch::tapControl(window, touch, button);
    };
    QVERIFY(openBackup(directory.filePath(QStringLiteral("missing.osf"))));
    QTRY_VERIFY(dialog->property("opened").toBool());
    window->grabWindow();
    QVERIFY(tapImport());
    QTRY_VERIFY(!backup.error().isEmpty());
    auto *failedMessage = sceneItem(window->contentItem(), QStringLiteral("placeBackupError"));
    QVERIFY(failedMessage && failedMessage->isVisible());
    QCOMPARE(failedMessage->property("text").toString(), backup.error());
    QCOMPARE(favorites.rowCount(), 0);
    QVERIFY(QMetaObject::invokeMethod(dialog, "close"));
    QTRY_VERIFY(!dialog->property("visible").toBool());
    QVERIFY(openBackup(path));
    QTRY_VERIFY(dialog->property("opened").toBool());
    window->grabWindow();
    QCOMPARE(dialog->property("externalName").toString(), QFileInfo(path).fileName());
    auto *message = sceneItem(window->contentItem(), QStringLiteral("placeBackupError"));
    QVERIFY(message);
    const auto text = message->property("text").toString();
    const bool visible = message->isVisible();
    QVERIFY2(text.isEmpty() && !visible,
             qPrintable(QStringLiteral("Reopened backup: visible=%1, text='%2'").arg(visible).arg(text)));
    saveScreenshot(window, QStringLiteral("phone-external-backup.png"));
    QVERIFY(tapImport());
    QTRY_COMPARE(favorites.rowCount(), 1);
    QVERIFY(backup.error().isEmpty());
    QVERIFY(dialog->property("externalName").toString().isEmpty());
    auto *result = sceneItem(window->contentItem(), QStringLiteral("placeBackupResult"));
    QVERIFY(result && result->isVisible());
    QCOMPARE(result->property("text").toString(), backup.result());
    QVERIFY(QMetaObject::invokeMethod(dialog, "close"));
    QTRY_VERIFY(!dialog->property("visible").toBool());
    QVERIFY(openBackup(path));
    QTRY_VERIFY(dialog->property("opened").toBool());
    result = sceneItem(window->contentItem(), QStringLiteral("placeBackupResult"));
    QVERIFY(result && !result->isVisible());
    QVERIFY(result->property("text").toString().isEmpty());
    QVERIFY(!backup.result().isEmpty());
}

namespace {
void chooseBackupFile(QObject *picker, const QString &target)
{
    QQuickItem *entry = nullptr;
    QTRY_VERIFY((entry = visibleItemWithTextInVisibleWindows(QStringLiteral("walk.osf"))));
    QPointer<QQuickWindow> importWindow = entry->window();
    QVERIFY(importWindow);
    importWindow->requestActivate();
    QVERIFY(QTest::qWaitForWindowActive(importWindow));
    QVERIFY(importWindow);
    entry = visibleItemWithText(importWindow, QStringLiteral("walk.osf"));
    QVERIFY(entry && entry->window() == importWindow);
    QTest::mouseClick(importWindow, Qt::LeftButton, Qt::NoModifier, sceneCenter(entry));
    QTRY_COMPARE(picker->property("selectedFile").toUrl(), QUrl::fromLocalFile(target));
    QVERIFY(importWindow);
    QPointer<QQuickItem> open = visibleItemWithText(importWindow, QStringLiteral("Open"));
    QVERIFY(open);
    QTRY_VERIFY(importWindow && open && open->window() == importWindow && open->isEnabled());
    QTest::mouseClick(importWindow, Qt::LeftButton, Qt::NoModifier, sceneCenter(open));
}

void saveBackupFile()
{
    QPointer<QQuickItem> field;
    QTRY_VERIFY((field = fileNameTextField(PickerWindows::Visible)));
    QPointer<QQuickWindow> exportWindow = field->window();
    QVERIFY(exportWindow);
    exportWindow->requestActivate();
    QVERIFY(QTest::qWaitForWindowActive(exportWindow));
    QVERIFY(exportWindow);
    field = fileNameTextField(PickerWindows::Visible);
    QVERIFY(field && field->window() == exportWindow);
    field->forceActiveFocus();
    QTRY_VERIFY(exportWindow && field && field->window() == exportWindow && field->hasActiveFocus());
    QTest::keyClick(exportWindow, Qt::Key_A, Qt::ControlModifier);
    for (const auto key : {Qt::Key_W, Qt::Key_A, Qt::Key_L, Qt::Key_K,
                           Qt::Key_Period, Qt::Key_O, Qt::Key_S, Qt::Key_F}) {
        QVERIFY(exportWindow && field && field->window() == exportWindow);
        QTest::keyClick(exportWindow, key);
    }
    QVERIFY(exportWindow && field && field->window() == exportWindow);
    QCOMPARE(field->property("text").toString(), QStringLiteral("walk.osf"));
    QPointer<QQuickItem> save = visibleItemWithText(exportWindow, QStringLiteral("Save"));
    QVERIFY(save);
    QTRY_VERIFY(exportWindow && save && save->window() == exportWindow && save->isEnabled());
    QTest::mouseClick(exportWindow, Qt::LeftButton, Qt::NoModifier, sceneCenter(save));
}

void checkExportedFavorite(const QTemporaryDir &directory, const QString &target)
{
    Favorites restoredFavorites(directory.filePath(QStringLiteral("restored-favorites.gpx")));
    Tracks restoredTracks(directory.filePath(QStringLiteral("restored-tracks")));
    PlaceBackup restoredBackup(restoredFavorites, restoredTracks);
    QVERIFY2(restoredBackup.importArchive(QUrl::fromLocalFile(target)),
             qPrintable(restoredBackup.error()));
    QCOMPARE(restoredFavorites.rowCount(), 1);
    const auto details = restoredFavorites.favoriteDetails(0);
    QCOMPARE(details.value(QStringLiteral("group")).toString(), QStringLiteral("Walks"));
    QCOMPARE(details.value(QStringLiteral("name")).toString(), QStringLiteral("River walk"));
    QCOMPARE(details.value(QStringLiteral("location")).toPointF(), QPointF(24.15, 56.93));
}
}

void MapViewTest::opensPlaceBackupWithTouch()
{
    QFETCH(bool, import);
    if (!import) {
        for (const bool rtl : {false, true}) {
            for (const int height : {420, 600}) {
                checkBackupGroupEdges(rtl, height);
                if (QTest::currentTestFailed())
                    return;
            }
        }
    }
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    Favorites favorites(directory.filePath(QStringLiteral("favorites.gpx")));
    Tracks tracks(directory.filePath(QStringLiteral("tracks")));
    PlaceBackup backup(favorites, tracks);
    backup.setStyleDirectory(directory.filePath(QStringLiteral("rendering")));
    backup.setMapDirectory(directory.filePath(QStringLiteral("maps")));
    QVERIFY(favorites.add(QStringLiteral("River walk"), QStringLiteral("Walks"), {24.15, 56.93}));
    const auto target = directory.filePath(QStringLiteral("walk.osf"));
    const auto stylePath = directory.filePath(QStringLiteral("rendering/picker.render.xml"));
    const auto styleBytes = QByteArrayLiteral("<renderingStyle name=\"picker\" depends=\"default\"/>");
    if (import) {
        QVERIFY(QDir().mkpath(directory.filePath(QStringLiteral("rendering"))));
        QFile style(stylePath);
        QVERIFY(style.open(QIODevice::WriteOnly));
        QCOMPARE(style.write(styleBytes), qint64(styleBytes.size()));
        style.close();
        QVERIFY2(backup.exportSelected(QUrl::fromLocalFile(target), true, false, false,
                                      false, false, true), qPrintable(backup.error()));
        QVERIFY(QFile::remove(stylePath));
        QCOMPARE(favorites.rowCount(), 1);
    }
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("placeBackup"), QVariant::fromValue(&backup)},
                                           {QStringLiteral("width"), 390}, {QStringLiteral("height"), 720}});
    QVERIFY(window);
    auto *dialog = window->findChild<QObject *>(QStringLiteral("placeBackupDialog"));
    auto *action = window->findChild<QObject *>(QStringLiteral("placeBackupAction"));
    QVERIFY(dialog && action && action->property("visible").toBool());
    auto *drawer = window->findChild<QObject *>(QStringLiteral("mainDrawer"));
    auto *drawerTouch = QTest::createTouchDevice();
    tapDrawerAction(window, drawer, action, drawerTouch,
                    QStringLiteral("phone-drawer-backup-icon.png"));
    if (QTest::currentTestFailed()) return;
    QTRY_VERIFY(dialog->property("opened").toBool());
    waitForLayers(window);
    const QUrl invalid(QStringLiteral("https://example.invalid/test.osf"));
    QVERIFY(!backup.importArchive(invalid));
    auto *error = sceneItem(window->contentItem(), QStringLiteral("placeBackupError"));
    QVERIFY(error && !error->isVisible());
    QVariant imported;
    QVERIFY(QMetaObject::invokeMethod(dialog, "importFile", Q_RETURN_ARG(QVariant, imported),
                                      Q_ARG(QVariant, QVariant(invalid))));
    QVERIFY(!imported.toBool());
    QVERIFY(!backup.error().isEmpty());
    QTRY_VERIFY(error && error->isVisible());
    auto *accessibleError = QAccessible::queryAccessibleInterface(error);
    QVERIFY(accessibleError);
    QCOMPARE(accessibleError->role(), QAccessible::AlertMessage);
    QCOMPARE(accessibleError->text(QAccessible::Name), backup.error());
    auto *touch = QTest::createTouchDevice();
    const auto tap = [window, touch](QQuickItem *item) {
        if (!item || !item->isVisible())
            return false;
        revealControl(item);
        return CheckedTouch::tapControl(window, touch, item);
    };
    auto *placesGroup = sceneItem(window->contentItem(), QStringLiteral("backupPlacesGroup"));
    auto *placesSelection = sceneItem(window->contentItem(), QStringLiteral("backupPlacesGroupSelection"));
    auto *category = sceneItem(window->contentItem(), QStringLiteral("backupTracks"));
    QVERIFY(placesGroup && placesSelection && category);
    QVERIFY(!category->isVisible());
    QCOMPARE(placesSelection->property("checkState").toInt(), int(Qt::Checked));
    auto *accessibleSelection = QAccessible::queryAccessibleInterface(placesSelection);
    QVERIFY(accessibleSelection);
    QCOMPARE(accessibleSelection->role(), QAccessible::CheckBox);
    QCOMPARE(accessibleSelection->text(QAccessible::Name), QStringLiteral("Select all: My Places"));
    QVERIFY(placesSelection->height() >= placesGroup->height() * 3.0 / 3.5 - 1);
    QVERIFY(placesSelection->width() >= placesGroup->height() * 3.0 / 3.5 - 1);
    revealControl(placesSelection);
    const auto upperPoint = placesSelection->mapToScene(
        QPointF(placesSelection->width() / 2, 3)).toPoint();
    QTest::touchEvent(window, touch).press(0, upperPoint, window);
    QTest::touchEvent(window, touch).release(0, upperPoint, window);
    QTRY_COMPARE(placesSelection->property("checkState").toInt(), int(Qt::Unchecked));
    QVERIFY(!category->isVisible());
    QVERIFY(tap(placesSelection));
    QTRY_COMPARE(placesSelection->property("checkState").toInt(), int(Qt::Checked));
    QVERIFY(!category->isVisible());
    QVERIFY(tap(placesGroup));
    QTRY_VERIFY(category->isVisible());
    QVERIFY(tap(category));
    QTRY_VERIFY(!category->property("checked").toBool());
    QTRY_COMPARE(placesSelection->property("checkState").toInt(), int(Qt::PartiallyChecked));
    auto *favoriteCategory = sceneItem(window->contentItem(), QStringLiteral("backupFavorites"));
    auto *smartCategory = sceneItem(window->contentItem(), QStringLiteral("backupSmartFolders"));
    auto *importButton = sceneItem(window->contentItem(), QStringLiteral("importPlaceBackup"));
    auto *exportButton = sceneItem(window->contentItem(), QStringLiteral("exportPlaceBackup"));
    QVERIFY(favoriteCategory && smartCategory && importButton && exportButton);
    QVERIFY(tap(placesSelection));
    QTRY_COMPARE(placesSelection->property("checkState").toInt(), int(Qt::Checked));
    QVERIFY(tap(placesSelection));
    QTRY_COMPARE(placesSelection->property("checkState").toInt(), int(Qt::Unchecked));
    QTRY_VERIFY(!favoriteCategory->property("checked").toBool());
    QTRY_VERIFY(!smartCategory->property("checked").toBool());
    QVERIFY(!importButton->isEnabled());
    QVERIFY(!exportButton->isEnabled());
    QVERIFY(tap(sceneItem(window->contentItem(), QStringLiteral("backupResourcesGroup"))));
    auto *styleCategory = sceneItem(window->contentItem(), QStringLiteral("backupStyles"));
    QVERIFY(styleCategory);
    QTRY_VERIFY(styleCategory->isVisible());
    QVERIFY(tap(styleCategory));
    QTRY_VERIFY(styleCategory->property("checked").toBool());
    QVERIFY(importButton->isEnabled());
    QVERIFY(exportButton->isEnabled());
    QVERIFY(tap(styleCategory));
    QTRY_VERIFY(!styleCategory->property("checked").toBool());
    auto *mapCategory = sceneItem(window->contentItem(), QStringLiteral("backupMaps"));
    QVERIFY(mapCategory && mapCategory->isVisible());
    QVERIFY(tap(mapCategory));
    QTRY_VERIFY(mapCategory->property("checked").toBool());
    QVERIFY(importButton->isEnabled());
    QVERIFY(tap(mapCategory));
    QTRY_VERIFY(!mapCategory->property("checked").toBool());
    QVERIFY(tap(favoriteCategory));
    QTRY_VERIFY(favoriteCategory->property("checked").toBool());
    if (!import)
        saveScreenshot(window, QStringLiteral("phone-place-backup.png"));

    const auto name = import ? QStringLiteral("importPlaceBackup") : QStringLiteral("exportPlaceBackup");
    auto *picker = dialog->findChild<QObject *>(name + QStringLiteral("Picker"));
    QVERIFY(picker);
    constexpr int dontUseNativeDialog = 0x00000008;
    QVERIFY(picker->setProperty("options", dontUseNativeDialog));
    QVERIFY(picker->setProperty("currentFolder", QUrl::fromLocalFile(directory.path())));
    auto *button = sceneItem(window->contentItem(), name);
    QVERIFY(button && button->isVisible() && button->isEnabled());
    QVERIFY(CheckedTouch::tapControl(window, touch, button));
    QTRY_VERIFY(picker->property("visible").toBool());
    QVERIFY(!error->isVisible());
    QVERIFY(error->property("text").toString().isEmpty());

    if (import) {
        chooseBackupFile(picker, target);
        if (QTest::currentTestFailed())
            return;
        QTRY_VERIFY2(favorites.rowCount() == 2, qPrintable(backup.error()));
        QVERIFY(!QFileInfo::exists(stylePath));
    } else {
        saveBackupFile();
        if (QTest::currentTestFailed())
            return;
        QTRY_VERIFY2(QFile::exists(target), qPrintable(backup.error()));
        checkExportedFavorite(directory, target);
        if (QTest::currentTestFailed())
            return;
    }
    QTRY_VERIFY(!picker->property("visible").toBool());
    auto *result = sceneItem(window->contentItem(), QStringLiteral("placeBackupResult"));
    QTRY_VERIFY(result && result->isVisible());
    QCOMPARE(result->property("text").toString(), backup.result());
    if (import) {
        QVERIFY2(backup.importSelected(QUrl::fromLocalFile(target), false, false, false,
                                       false, false, true), qPrintable(backup.error()));
        QFile restoredStyle(stylePath);
        QVERIFY(restoredStyle.open(QIODevice::ReadOnly));
        QCOMPARE(restoredStyle.readAll(), styleBytes);
    }
}
