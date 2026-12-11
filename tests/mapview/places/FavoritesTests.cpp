#include <OsmAndCore/QtExtensions.h>

#include "MapViewTest.h"
#include "mapview/TestSupport.h"
#include "map/MapView.h"
#include "search/NavigationHistoryRecorder.h"

#include <QByteArray>
#include <QAccessible>
#include <QClipboard>
#include <QDateTime>
#include <QFile>
#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QTemporaryDir>
#include <QtTest>

#include <OsmAndCore/GpxDocument.h>
#include <OsmAndCore/IFavoriteLocationsCollection.h>

using namespace MapViewTestSupport;

void MapViewTest::storesAndImportsFavorites()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto path = directory.filePath(QStringLiteral("favorites/favorites.gpx"));
    QFile source(directory.filePath(QStringLiteral("android.gpx")));
    QVERIFY(source.open(QIODevice::WriteOnly));
    const QByteArray gpx = R"(<gpx version="1.1" xmlns="http://www.topografix.com/GPX/1/1" xmlns:osmand="https://osmand.net">
        <wpt lat="56.923128" lon="24.169659"><ele>24.5</ele><time>2025-03-20T12:15:00Z</time>
          <name>Park &amp; Ride</name><desc>North entrance</desc><type>Travel</type>
          <extensions><osmand:color>#ff123456</osmand:color><osmand:hidden>true</osmand:hidden>
          <osmand:address>Riga</osmand:address></extensions>
        </wpt>
        <extensions><osmand:points_groups><osmand:group name="Travel" color="#ff543210" icon="special_star"
          background="circle"/></osmand:points_groups></extensions>
        </gpx>)";
    QCOMPARE(source.write(gpx), gpx.size());
    source.close();

    {
        Favorites favorites(path);
        QVERIFY(favorites.importGpx(QUrl::fromLocalFile(source.fileName())));
        QCOMPARE(favorites.rowCount(), 1);
        QVERIFY(!favorites.importGpx(QUrl::fromLocalFile(source.fileName())));
        QVERIFY(!favorites.error().isEmpty());
        QCOMPARE(favorites.rowCount(), 1);
        QVERIFY(favorites.add(QStringLiteral("Lunch"), QStringLiteral("Travel"), {24.15, 56.93}));
        QVERIFY(!favorites.add(QStringLiteral("Lunch"), QStringLiteral("Travel"), {24.16, 56.93}));
        QVERIFY(!favorites.add(QStringLiteral("Invalid"), {}, {181, 56.93}));
        QCOMPARE(favorites.rowCount(), 2);
    }

    Favorites restored(path);
    QCOMPARE(restored.rowCount(), 2);
    QCOMPARE(restored.mapLocations()->getVisibleFavoriteLocationsCount(), 1u);
    const auto document = OsmAnd::GpxDocument::loadFrom(path);
    QVERIFY(document);
    QCOMPARE(document->points.first()->name, QStringLiteral("Park & Ride"));
    QVERIFY(document->pointsGroups.contains(QStringLiteral("Travel")));
    QCOMPARE(document->pointsGroups.value(QStringLiteral("Travel"))->iconName, QStringLiteral("special_star"));

    QFile original(path);
    QVERIFY(original.open(QIODevice::ReadOnly));
    const auto originalBytes = original.readAll();
    original.close();
    QVERIFY(!restored.exportGpx(QUrl::fromLocalFile(source.fileName() + QStringLiteral("/favorites.gpx"))));
    QVERIFY(!restored.error().isEmpty());
    const auto exportedPath = directory.filePath(QStringLiteral("exported.gpx"));
    QVERIFY(restored.exportGpx(QUrl::fromLocalFile(exportedPath)));
    QVERIFY(restored.error().isEmpty());
    QVERIFY(original.open(QIODevice::ReadOnly));
    QCOMPARE(original.readAll(), originalBytes);
    original.close();
    const auto exported = OsmAnd::GpxDocument::loadFrom(exportedPath);
    QVERIFY(exported);
    QCOMPARE(exported->points.size(), 2);
    QCOMPARE(exported->points.first()->name, QStringLiteral("Park & Ride"));
    QCOMPARE(exported->points.first()->description, QStringLiteral("North entrance"));
    QCOMPARE(exported->points.first()->elevation, 24.5);
    QCOMPARE(exported->points.first()->timestamp, QDateTime::fromString(QStringLiteral("2025-03-20T12:15:00Z"), Qt::ISODate));
    QCOMPARE(exported->points.first()->getValues().value(QStringLiteral("address")).toString(), QStringLiteral("Riga"));
    QCOMPARE(exported->pointsGroups.value(QStringLiteral("Travel"))->iconName, QStringLiteral("special_star"));

    Favorites imported(directory.filePath(QStringLiteral("other/favorites.gpx")));
    QVERIFY(imported.importGpx(QUrl::fromLocalFile(exportedPath)));
    QCOMPARE(imported.rowCount(), 2);
    QCOMPARE(imported.mapLocations()->getVisibleFavoriteLocationsCount(), 1u);
    QVERIFY(restored.remove(0));
    QCOMPARE(Favorites(path).rowCount(), 1);

    Favorites unwritable(source.fileName() + QStringLiteral("/favorites.gpx"));
    QVERIFY(!unwritable.add(QStringLiteral("Lunch"), {}, {24.15, 56.93}));
    QCOMPARE(unwritable.rowCount(), 0);

    Favorites identity(directory.filePath(QStringLiteral("identity.gpx")));
    const QPointF location(24.1, 56.9);
    QVERIFY(identity.add(QStringLiteral("First"), QStringLiteral("A"), location));
    QVERIFY(identity.add(QStringLiteral("Second"), QStringLiteral("A"), location));
    const auto selected = identity.favoriteDetails(0);
    QVERIFY(identity.remove(0));
    const auto remaining = identity.favoriteDetails(0);
    QCOMPARE(remaining.value(QStringLiteral("location")).toPointF(), location);
    QVERIFY(!identity.editFavorite(0, selected, QStringLiteral("Wrong"), QStringLiteral("A"), {}, {}));
    QCOMPARE(identity.favoriteDetails(0), remaining);
    QCOMPARE(Favorites(directory.filePath(QStringLiteral("identity.gpx"))).favoriteDetails(0), remaining);
}

void MapViewTest::storesAndroidParkingPosition()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto path = directory.filePath(QStringLiteral("favorites.gpx"));
    QFile reminder(directory.filePath(QStringLiteral("parking.ics")));
    const auto reminderUrl = QUrl::fromLocalFile(reminder.fileName());
    const QPointF first(24.15, 56.93);
    const QPointF second(24.16, 56.94);
    {
        Favorites favorites(path);
        QVERIFY(favorites.parking().isEmpty());
        QVERIFY(!favorites.exportParkingReminder(reminderUrl));
        QVERIFY(!favorites.removeParking());
        QVERIFY(!favorites.setParking({181, 56.94}, 30));
        QVERIFY(!favorites.setParking(first, 31));
        QVERIFY(favorites.add(QStringLiteral("parking"), QStringLiteral("Other"), first));
        QVERIFY(favorites.setParking(first, 0));
        QVERIFY(!favorites.parking().value(QStringLiteral("pickup")).toDateTime().isValid());
        QVERIFY(!favorites.exportParkingReminder(reminderUrl));
        QVERIFY(!reminder.exists());
        QVERIFY(favorites.setParking(second, 45));
        QCOMPARE(favorites.rowCount(), 2);
    }

    Favorites restored(path);
    QCOMPARE(restored.parking().value(QStringLiteral("location")).toPointF(), second);
    QCOMPARE(restored.mapLocations()->getVisibleFavoriteLocationsCount(), 2u);
    QCOMPARE(restored.mapLocations(false)->getVisibleFavoriteLocationsCount(), 1u);
    const auto start = restored.parking().value(QStringLiteral("started")).toDateTime();
    const auto pickup = restored.parking().value(QStringLiteral("pickup")).toDateTime();
    QVERIFY(start.isValid());
    QCOMPARE(start.secsTo(pickup), 45 * 60);
    QVERIFY(!restored.exportParkingReminder(QUrl(QStringLiteral("https://example.test/parking.ics"))));
    QVERIFY(!restored.exportParkingReminder(QUrl::fromLocalFile(path)));
    QVERIFY(restored.exportParkingReminder(reminderUrl));
    QVERIFY(restored.error().isEmpty());
    QVERIFY(reminder.open(QIODevice::ReadOnly));
    const auto event = reminder.readAll();
    const auto pickupUtc = pickup.toUTC().toString(QStringLiteral("yyyyMMdd'T'HHmmss'Z'")).toLatin1();
    QVERIFY(event.contains("DTSTART:" + pickupUtc + "\r\n"));
    QVERIFY(event.contains("GEO:56.9400000;24.1600000\r\n"));
    QVERIFY(event.contains("BEGIN:VALARM\r\nACTION:DISPLAY\r\nTRIGGER:PT0S\r\n"));
    const auto document = OsmAnd::GpxDocument::loadFrom(path);
    QVERIFY(document && document->points.size() == 2);
    const auto &point = *document->points.last();
    QCOMPARE(point.name, QStringLiteral("parking"));
    QCOMPARE(point.type, QStringLiteral("personal"));
    QCOMPARE(point.getValues().value(QStringLiteral("point_type")).toString(), QStringLiteral("parking"));
    QCOMPARE(point.getValues().value(QStringLiteral("pickup_date")).toString(), pickup.toString(Qt::ISODateWithMs));
    QVERIFY(restored.removeParking());
    QVERIFY(Favorites(path).parking().isEmpty());
    QCOMPARE(Favorites(path).rowCount(), 1);

    QFile legacy(directory.filePath(QStringLiteral("legacy.gpx")));
    QVERIFY(legacy.open(QIODevice::WriteOnly));
    const QByteArray legacyGpx = R"(<gpx version="1.1" xmlns="http://www.topografix.com/GPX/1/1" xmlns:osmand="https://osmand.net">
      <wpt lat="47.13821" lon="9.52099"><time>2026-10-27T02:05:33Z</time>
      <name>parking</name><type>personal</type><extensions><osmand:point_type>parking</osmand:point_type>
      <osmand:creation_date>2026-10-27T03:05:33Z</osmand:creation_date>
      <osmand:calendar_event>true</osmand:calendar_event></extensions></wpt></gpx>)";
    QCOMPARE(legacy.write(legacyGpx), legacyGpx.size());
    legacy.close();
    Favorites imported(directory.filePath(QStringLiteral("imported.gpx")));
    QVERIFY(imported.importGpx(QUrl::fromLocalFile(legacy.fileName())));
    const auto expected = QDateTime::fromString(QStringLiteral("2026-10-27T03:05:33Z"), Qt::ISODate);
    QCOMPARE(imported.parking().value(QStringLiteral("pickup")).toDateTime(), expected);
    QVERIFY(imported.parking().value(QStringLiteral("calendarEvent")).toBool());
    Favorites backup(directory.filePath(QStringLiteral("backup.gpx")));
    const auto incoming = OsmAnd::GpxDocument::loadFrom(legacy.fileName());
    QVERIFY(incoming);
    QVERIFY(backup.importBackup({incoming}));
    QCOMPARE(Favorites(directory.filePath(QStringLiteral("backup.gpx")))
                 .parking().value(QStringLiteral("pickup")).toDateTime(), expected);
}

void MapViewTest::managesParkingWithTouch_data()
{
    QTest::addColumn<bool>("exportReminder");
    QTest::newRow("set-and-remove") << false;
    QTest::newRow("calendar-export") << true;
}

void MapViewTest::managesParkingWithTouch()
{
    QFETCH(bool, exportReminder);
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    Favorites favorites(directory.filePath(QStringLiteral("favorites.gpx")));
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                 {QStringLiteral("favorites"), QVariant::fromValue(&favorites)}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window && QTest::qWaitForWindowActive(window));
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    const auto fixture = QUrl::fromLocalFile(QStringLiteral(OSMLIN_TEST_MAP));
    map->restoreMaps({fixture}, {24.159547, 56.92607}, 16);
    QTRY_COMPARE(map->openedMaps(), QList<QUrl>{fixture});
    QTRY_VERIFY(map->mapAvailable());
    QTRY_VERIFY(hasMapDetail(mapImage(window)));

    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    auto *touch = QTest::createTouchDevice();
    const auto tap = [&](const char *name) {
        auto *control = item(name);
        QVERIFY(control && control->isVisible());
        const auto center = sceneCenter(control);
        QTest::touchEvent(window, touch).press(0, center, window);
        QTest::touchEvent(window, touch).release(0, center, window);
    };
    const auto position = sceneCenter(map) + QPoint(40, 35);
    QVERIFY(QRect(QPoint(), window->size()).contains(position));
    QTest::touchEvent(window, touch).press(0, position, window);
    QTest::touchEvent(window, touch).release(0, position, window);
    QTest::touchEvent(window, touch).press(0, position, window);
    QTRY_VERIFY(item("placePanel") && item("placePanel")->isVisible());
    QTest::touchEvent(window, touch).release(0, position, window);
    auto *opener = item("openPlaceActions");
    QVERIFY(opener && opener->isVisible());
    auto *actionsSheet = window->findChild<QObject *>(QStringLiteral("placeActionsSheet"));
    QVERIFY(actionsSheet);
    tapPlaceAction(window, touch, "parkingPlace");
    QTRY_VERIFY(!actionsSheet->property("opened").toBool());
    QTRY_VERIFY(item("limitedParking") && item("limitedParking")->isVisible());
    tap("limitedParking");
    QTRY_VERIFY(item("parkingMinutes") && item("parkingMinutes")->isVisible());
    auto *picker = window->findChild<QObject *>(QStringLiteral("parkingReminderExport"));
    QVERIFY(picker);
    if (exportReminder) {
        constexpr int dontUseNativeDialog = 0x00000008;
        QVERIFY(picker->setProperty("options", dontUseNativeDialog));
        QVERIFY(picker->setProperty("currentFolder", QUrl::fromLocalFile(directory.path())));
        QTRY_VERIFY(item("exportParkingReminder") && item("exportParkingReminder")->isVisible());
        window->grabWindow();
        tap("exportParkingReminder");
        QTRY_VERIFY(item("exportParkingReminder")->property("checked").toBool());
    }
    tap("saveParking");
    QTRY_VERIFY(!favorites.parking().isEmpty());
    QTRY_VERIFY(item("placePanel")->property("parkedHere").toBool());
    if (exportReminder) {
        QTRY_VERIFY(picker->property("visible").toBool());
        const auto target = directory.filePath(QStringLiteral("parking.ics"));
        QCOMPARE(picker->property("currentFile").toUrl().toLocalFile(), target);
        QVERIFY(picker->setProperty("selectedFile", QUrl::fromLocalFile(target)));
        QVERIFY(QMetaObject::invokeMethod(picker, "accept"));
        QTRY_VERIFY(!picker->property("visible").toBool());
        QTRY_VERIFY(QFileInfo::exists(target));
        return;
    }
    QVERIFY(!picker->property("visible").toBool());
    QTRY_VERIFY(item("placePanel")->property("parkingDetails").toString().contains(QStringLiteral("Pick up by")));
    auto *panel = item("placePanel");
    const auto pickup = favorites.parking().value(QStringLiteral("pickup")).toDateTime().toMSecsSinceEpoch();
    QVERIFY(panel->setProperty("parkingNow", double(pickup - 120000)));
    QTRY_VERIFY(panel->property("parkingDetails").toString().contains(QStringLiteral("2 min left")));
    QVERIFY(panel->setProperty("parkingNow", double(pickup + 120000)));
    QTRY_VERIFY(panel->property("parkingDetails").toString().contains(QStringLiteral("2 min overdue")));
    QVERIFY(panel->setProperty("parkingNow", double(pickup)));
    QTRY_VERIFY(panel->property("parkingDetails").toString().contains(QStringLiteral("0 min left")));
    saveScreenshot(window, QStringLiteral("phone-parking-position.png"));
    auto *action = window->findChild<QObject *>(QStringLiteral("parkingAction"));
    QVERIFY(action && action->property("visible").toBool());
    tapPlaceAction(window, touch, "parkingPlace");
    QTRY_VERIFY(item("saveParking") && item("saveParking")->isVisible());
    tap("saveParking");
    QTRY_VERIFY(favorites.parking().isEmpty());
    QTRY_VERIFY(!item("placePanel")->isVisible());
    QTRY_VERIFY(!action->property("visible").toBool());
}

void MapViewTest::exportsFavoritesFromPhone()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    Favorites favorites(directory.filePath(QStringLiteral("favorites.gpx")));
    QVERIFY(favorites.add(QStringLiteral("River walk"), QStringLiteral("Travel"), {24.15, 56.93}));
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("favorites"), QVariant::fromValue(&favorites)},
                                 {QStringLiteral("width"), 390}, {QStringLiteral("height"), 720}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
    QVERIFY(window);
    QVERIFY(QTest::qWaitForWindowActive(window));
    QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject *>(QStringLiteral("favoritesAction")), "trigger"));
    waitForLayers(window);
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("favoriteEntry")));
    saveScreenshot(window, QStringLiteral("phone-favorites-export.png"));
    auto *action = window->findChild<QObject *>(QStringLiteral("exportFavoritesAction"));
    QVERIFY(action);
    auto *picker = window->findChild<QObject *>(QStringLiteral("exportFavoritesPicker"));
    QVERIFY(picker);
    // Keep the dialog in the Qt Quick scene rather than using a desktop portal.
    constexpr int dontUseNativeDialog = 0x00000008;
    QVERIFY(picker->setProperty("options", dontUseNativeDialog));
    QVERIFY(picker->setProperty("currentFolder", QUrl::fromLocalFile(directory.path())));
    QVERIFY(QMetaObject::invokeMethod(action, "trigger"));
    const auto fileName = [] {
        for (auto *topLevel : QGuiApplication::topLevelWindows()) {
            if (auto *quick = qobject_cast<QQuickWindow *>(topLevel)) {
                if (auto *field = sceneItem(quick->contentItem(), QStringLiteral("fileNameTextField"));
                    field && field->isVisible())
                    return field;
            }
        }
        return static_cast<QQuickItem *>(nullptr);
    };
    QTRY_VERIFY(fileName());
    auto *dialogWindow = fileName()->window();
    dialogWindow->requestActivate();
    QVERIFY(QTest::qWaitForWindowActive(dialogWindow));
    fileName()->forceActiveFocus();
    QTRY_VERIFY(fileName()->hasActiveFocus());
    QTest::keyClick(dialogWindow, Qt::Key_A, Qt::ControlModifier);
    for (const auto key : {Qt::Key_E, Qt::Key_X, Qt::Key_P, Qt::Key_O, Qt::Key_R, Qt::Key_T,
                           Qt::Key_Period, Qt::Key_G, Qt::Key_P, Qt::Key_X})
        QTest::keyClick(dialogWindow, key);
    QCOMPARE(fileName()->property("text").toString(), QStringLiteral("export.gpx"));
    const auto findSave = [](auto &search, QQuickItem *item) -> QQuickItem * {
        if (item->isVisible() && item->property("text") == QStringLiteral("Save"))
            return item;
        for (auto *child : item->childItems()) {
            if (auto *button = search(search, child))
                return button;
        }
        return nullptr;
    };
    auto *save = findSave(findSave, dialogWindow->contentItem());
    QVERIFY(save);
    QTRY_VERIFY(save->isEnabled());
    saveScreenshot(dialogWindow, QStringLiteral("phone-favorites-save-dialog.png"));
    QTest::mouseClick(dialogWindow, Qt::LeftButton, Qt::NoModifier, sceneCenter(save));
    const auto target = directory.filePath(QStringLiteral("export.gpx"));
    QTRY_VERIFY(QFile::exists(target));
    const auto document = OsmAnd::GpxDocument::loadFrom(target);
    QVERIFY(document);
    QCOMPARE(document->points.size(), 1);
    QCOMPARE(document->points.first()->name, QStringLiteral("River walk"));
}

void MapViewTest::deletesFavoriteGroupsWithTouch()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto favoritesPath = directory.filePath(QStringLiteral("favorites.gpx"));
    const auto markersPath = directory.filePath(QStringLiteral("markers.json"));
    const QString group = QStringLiteral("River walks");
    const QString personal = QStringLiteral("personal");
    Favorites favorites(favoritesPath);
    MapMarkers markers(markersPath, &favorites);
    QVERIFY(favorites.add(QStringLiteral("Bridge"), group, {24.15, 56.93}));
    QVERIFY(favorites.add(QStringLiteral("Harbor"), group, {24.17, 56.94}));
    QVERIFY(favorites.add(QStringLiteral("Shop"), personal, {24.16, 56.95}));
    QVERIFY(favorites.setParking({24.16, 56.94}, 0));
    QVERIFY(markers.setFavoriteGroupEnabled(group, true));

    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("favorites"), QVariant::fromValue(&favorites)},
                                 {QStringLiteral("width"), 390}, {QStringLiteral("height"), 720}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
    QVERIFY(window);
    QVERIFY(QTest::qWaitForWindowActive(window));
    auto *action = window->findChild<QObject *>(QStringLiteral("favoritesAction"));
    QVERIFY(action);
    QVERIFY(QMetaObject::invokeMethod(action, "trigger"));
    waitForLayers(window);

    auto *touch = QTest::createTouchDevice();
    const auto tap = [&](const char *name) {
        auto *item = sceneItem(window->contentItem(), QString::fromLatin1(name));
        QVERIFY(item && item->isVisible());
        const auto center = sceneCenter(item);
        QTest::touchEvent(window, touch).press(0, center, window);
        QTest::touchEvent(window, touch).release(0, center, window);
    };
    auto *edit = window->findChild<QObject *>(QStringLiteral("editFavoriteGroupDialog"));
    auto *confirm = window->findChild<QObject *>(QStringLiteral("deleteFavoriteGroupDialog"));
    QVERIFY(edit && confirm);
    auto *move = window->findChild<QObject *>(QStringLiteral("moveFavoriteDialog"));
    QVERIFY(move);
    QVERIFY(move->setProperty("row", 0));
    QVERIFY(move->setProperty("group", group));
    QVERIFY(move->setProperty("original", favorites.favoriteDetails(0)));
    QVERIFY(QMetaObject::invokeMethod(move, "open"));
    QTRY_VERIFY(move->property("opened").toBool());
    auto *destination = sceneItem(window->contentItem(), QStringLiteral("favoriteDestination"));
    QVERIFY(destination);
    QVERIFY(destination->setProperty("currentIndex", favorites.groups().indexOf(personal)));
    QVERIFY(QFile::rename(favoritesPath, favoritesPath + QStringLiteral(".saved")));
    QVERIFY(QDir().mkdir(favoritesPath));
    tap("confirmFavoriteMove");
    auto *moveError = sceneItem(window->contentItem(), QStringLiteral("moveFavoriteError"));
    QTRY_VERIFY(moveError && moveError->isVisible());
    auto *accessibleMoveError = QAccessible::queryAccessibleInterface(moveError);
    QVERIFY(accessibleMoveError);
    QCOMPARE(accessibleMoveError->role(), QAccessible::AlertMessage);
    QCOMPARE(accessibleMoveError->text(QAccessible::Name), favorites.error());
    QCOMPARE(favorites.favoriteDetails(0).value(QStringLiteral("group")).toString(), group);
    QCOMPARE(markers.rowCount(), 2);
    QVERIFY(QDir().rmdir(favoritesPath));
    QVERIFY(QFile::rename(favoritesPath + QStringLiteral(".saved"), favoritesPath));
    tap("confirmFavoriteMove");
    QTRY_VERIFY(!move->property("visible").toBool());
    QCOMPARE(favorites.favoriteDetails(0).value(QStringLiteral("group")).toString(), personal);
    QVERIFY(favorites.move(0, group));
    QVERIFY(edit->setProperty("group", group));
    QVERIFY(QMetaObject::invokeMethod(edit, "open"));
    QTRY_VERIFY(edit->property("opened").toBool());
    auto *name = sceneItem(window->contentItem(), QStringLiteral("favoriteGroupName"));
    QVERIFY(name && name->isVisible());
    tap("favoriteGroupName");
    QVERIFY(name->setProperty("text", personal));
    tap("saveFavoriteGroup");
    auto *groupError = sceneItem(window->contentItem(), QStringLiteral("favoriteGroupError"));
    QTRY_VERIFY(groupError && groupError->isVisible());
    auto *accessibleError = QAccessible::queryAccessibleInterface(groupError);
    QVERIFY(accessibleError);
    QCOMPARE(accessibleError->role(), QAccessible::AlertMessage);
    QCOMPARE(accessibleError->text(QAccessible::Name), favorites.error());
    QVERIFY(name->setProperty("text", QStringLiteral("Renamed walks")));
    QVERIFY(QFile::rename(markersPath, markersPath + QStringLiteral(".saved")));
    QVERIFY(QDir().mkdir(markersPath));
    tap("saveFavoriteGroup");
    QTRY_VERIFY(!edit->property("visible").toBool());
    QCOMPARE(markers.favoriteGroups(), QStringList{QStringLiteral("Renamed walks")});
    QCOMPARE(markers.rowCount(), 2);
    QVERIFY(!markers.error().isEmpty());
    QVERIFY(QDir().rmdir(markersPath));
    QVERIFY(QFile::rename(markersPath + QStringLiteral(".saved"), markersPath));
    {
        Favorites reopenedFavorites(favoritesPath);
        MapMarkers reopenedMarkers(markersPath, &reopenedFavorites);
        QCOMPARE(reopenedMarkers.favoriteGroups(), QStringList{QStringLiteral("Renamed walks")});
        QCOMPARE(reopenedMarkers.rowCount(), 2);
    }
    QVERIFY(edit->setProperty("group", QStringLiteral("Renamed walks")));
    QVERIFY(QMetaObject::invokeMethod(edit, "open"));
    QTRY_VERIFY(edit->property("opened").toBool());
    tap("deleteFavoriteGroup");
    QTRY_VERIFY(confirm->property("opened").toBool());
    QCOMPARE(confirm->property("count").toInt(), 2);
    saveScreenshot(window, QStringLiteral("phone-delete-favorite-group.png"));
    tap("cancelDeleteFavoriteGroup");
    QTRY_VERIFY(!confirm->property("visible").toBool());
    QCOMPARE(favorites.removableGroupCount(QStringLiteral("Renamed walks")), 2);
    QCOMPARE(markers.rowCount(), 2);
    tap("deleteFavoriteGroup");
    QTRY_VERIFY(confirm->property("opened").toBool());
    QVERIFY(QFile::rename(favoritesPath, favoritesPath + QStringLiteral(".saved")));
    QVERIFY(QDir().mkdir(favoritesPath));
    tap("confirmDeleteFavoriteGroup");
    auto *deleteError = sceneItem(window->contentItem(), QStringLiteral("deleteFavoriteGroupError"));
    QTRY_VERIFY(deleteError && deleteError->isVisible());
    auto *accessibleDeleteError = QAccessible::queryAccessibleInterface(deleteError);
    QVERIFY(accessibleDeleteError);
    QCOMPARE(accessibleDeleteError->role(), QAccessible::AlertMessage);
    QCOMPARE(accessibleDeleteError->text(QAccessible::Name), favorites.error());
    QCOMPARE(favorites.removableGroupCount(QStringLiteral("Renamed walks")), 2);
    QCOMPARE(markers.rowCount(), 2);
    QVERIFY(QDir().rmdir(favoritesPath));
    QVERIFY(QFile::rename(favoritesPath + QStringLiteral(".saved"), favoritesPath));
    tap("confirmDeleteFavoriteGroup");
    QTRY_VERIFY(!edit->property("visible").toBool());
    QVERIFY(!favorites.groups().contains(QStringLiteral("Renamed walks")));
    QVERIFY(markers.favoriteGroups().isEmpty());
    QCOMPARE(markers.rowCount(), 0);

    QVERIFY(favorites.removeGroup(personal));
    QCOMPARE(favorites.removableGroupCount(personal), 0);
    QVERIFY(!favorites.parking().isEmpty());
    QVERIFY(!favorites.removeGroup(personal));
    Favorites restored(favoritesPath);
    MapMarkers restoredMarkers(markersPath, &restored);
    QCOMPARE(restored.groups(), QStringList{personal});
    QVERIFY(!restored.parking().isEmpty());
    QVERIFY(restoredMarkers.favoriteGroups().isEmpty());
}

void MapViewTest::managesFavoriteGroups()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto path = directory.filePath(QStringLiteral("favorites.gpx"));
    const auto home = QStringLiteral("Home");
    const auto travel = QStringLiteral("Travel");
    const auto outings = QStringLiteral("Outings");
    {
        Favorites favorites(path);
        QVERIFY(favorites.add(QStringLiteral("Cafe"), travel, {24.15, 56.93}));
        QVERIFY(favorites.add(QStringLiteral("Park"), home, {24.16, 56.94}));
        QCOMPARE(favorites.groups(), QStringList({home, travel}));
        QVERIFY(!favorites.editGroup(travel, home, QStringLiteral("#123abc"), false, false));
        QVERIFY(!favorites.editGroup(travel, outings, QStringLiteral("invalid"), false, false));
        QVERIFY(favorites.editGroup(travel, outings, QStringLiteral("#123abc"), false, true));
        QCOMPARE(favorites.mapLocations()->getVisibleFavoriteLocationsCount(), 1u);
        QVERIFY(favorites.add(QStringLiteral("Museum"), outings, {24.17, 56.95}));
        QCOMPARE(favorites.mapLocations()->getVisibleFavoriteLocationsCount(), 1u);
        QVERIFY(favorites.move(0, home));
        QCOMPARE(favorites.mapLocations()->getVisibleFavoriteLocationsCount(), 2u);
    }

    Favorites restored(path);
    QCOMPARE(restored.groups(), QStringList({home, outings}));
    QCOMPARE(restored.groupColor(outings), QColor(QStringLiteral("#123abc")));
    QVERIFY(!restored.groupVisible(outings));
    QCOMPARE(restored.mapLocations()->getVisibleFavoriteLocationsCount(), 2u);
    auto document = OsmAnd::GpxDocument::loadFrom(path);
    QCOMPARE(document->points.at(0)->type, home);
    QCOMPARE(document->points.at(0)->getValues().value(QStringLiteral("color")).toString(), QStringLiteral("#ff123abc"));
    QCOMPARE(document->points.at(2)->type, outings);
    QVERIFY(restored.editGroup(outings, outings, QStringLiteral("#bb2255"), true, false));
    QCOMPARE(restored.mapLocations()->getVisibleFavoriteLocationsCount(), 3u);

    const auto icon = QStringLiteral("special_walking");
    const auto shape = QStringLiteral("octagon");
    QVERIFY(!restored.editGroupAppearance(outings, outings, QStringLiteral("#318060"),
                                          QStringLiteral("../invalid"), shape, true, false));
    QVERIFY(restored.editGroupAppearance(outings, outings, QStringLiteral("#318060"),
                                         icon, shape, true, false));
    QVERIFY(restored.add(QStringLiteral("Trail"), outings, {24.18, 56.96}));

    Favorites reopened(path);
    QCOMPARE(reopened.groupIcon(outings), icon);
    QCOMPARE(reopened.groupBackground(outings), shape);
    document = OsmAnd::GpxDocument::loadFrom(path);
    QVERIFY(document);
    QCOMPARE(document->points.at(2)->getValues().value(QStringLiteral("icon")).toString(),
             QStringLiteral("special_star"));
    QCOMPARE(document->points.at(2)->getValues().value(QStringLiteral("background")).toString(),
             QStringLiteral("circle"));
    QVERIFY(reopened.editGroupAppearance(outings, outings, QStringLiteral("#318060"),
                                          icon, shape, true, true));
    document = OsmAnd::GpxDocument::loadFrom(path);
    QVERIFY(document);
    QCOMPARE(document->points.at(2)->getValues().value(QStringLiteral("icon")).toString(), icon);
    QCOMPARE(document->points.at(2)->getValues().value(QStringLiteral("background")).toString(), shape);

    const auto trail = reopened.favoriteDetails(3);
    QVERIFY(trail.value(QStringLiteral("editable")).toBool());
    QVERIFY(!reopened.editFavorite(3, trail, QStringLiteral("Museum"), outings, {}, {}));
    QVERIFY(reopened.editFavorite(3, trail, QStringLiteral("Hill trail"), outings,
                                  QStringLiteral("Steep at the start"), QStringLiteral("Forest road")));
    const auto selectedDetails = reopened.favoriteDetails(3);
    QVERIFY(!reopened.editFavorite(3, trail, QStringLiteral("Stale name"), outings, {}, {}));
    QCOMPARE(reopened.favoriteDetails(3), selectedDetails);
    Favorites edited(path);
    const auto details = edited.favoriteDetails(3);
    QCOMPARE(details.value(QStringLiteral("name")).toString(), QStringLiteral("Hill trail"));
    QCOMPARE(details.value(QStringLiteral("description")).toString(), QStringLiteral("Steep at the start"));
    QCOMPARE(details.value(QStringLiteral("address")).toString(), QStringLiteral("Forest road"));
    QCOMPARE(details.value(QStringLiteral("location")).toPointF(), trail.value(QStringLiteral("location")).toPointF());
    const QVariantMap appearance{{QStringLiteral("icon"), QStringLiteral("special_walking")},
                                 {QStringLiteral("background"), QStringLiteral("square")},
                                 {QStringLiteral("color"), QStringLiteral("#123456")}};
    QVERIFY(!edited.editFavoriteAppearance(3, details, QStringLiteral("Hill trail"), outings, {}, {},
                                           {{QStringLiteral("color"), QStringLiteral("not-a-color")}}));
    QVERIFY(edited.editFavoriteAppearance(3, details, QStringLiteral("Hill trail"), outings,
                                         QStringLiteral("Steep at the start"), QStringLiteral("Forest road"),
                                         appearance));
    QVERIFY(!edited.editFavoriteAppearance(3, details, QStringLiteral("Stale"), outings, {}, {}, appearance));
    Favorites appearanceRestored(path);
    auto pointDetails = appearanceRestored.favoriteDetails(3);
    QCOMPARE(pointDetails.value(QStringLiteral("icon")).toString(), QStringLiteral("special_walking"));
    QCOMPARE(pointDetails.value(QStringLiteral("background")).toString(), QStringLiteral("square"));
    QCOMPARE(pointDetails.value(QStringLiteral("color")).toString(), QStringLiteral("#ff123456"));
    QVERIFY(appearanceRestored.editFavorite(3, pointDetails, QStringLiteral("Renamed trail"), home, {}, {}));
    const auto persisted = OsmAnd::GpxDocument::loadFrom(path);
    QVERIFY(persisted);
    const auto values = persisted->points.at(3)->getValues();
    QCOMPARE(values.value(QStringLiteral("icon")).toString(), QStringLiteral("special_walking"));
    QCOMPARE(values.value(QStringLiteral("background")).toString(), QStringLiteral("square"));
    QCOMPARE(values.value(QStringLiteral("color")).toString(), QStringLiteral("#ff123456"));
    QVERIFY(!appearanceRestored.addFavorite(QStringLiteral("New"), outings, {24.2, 56.9}, {}, {},
                                            {{QStringLiteral("background"), QStringLiteral("bad")}}));
    QCOMPARE(appearanceRestored.rowCount(), 4);
    QVERIFY(appearanceRestored.addFavorite(QStringLiteral("New"), outings, {24.2, 56.9},
                                           QStringLiteral("Details"), QStringLiteral("Street"), appearance));
    QVERIFY(!appearanceRestored.addFavorite(QStringLiteral("New"), outings, {24.2, 56.9}, {}, {}, {}));
    const auto created = Favorites(path).favoriteDetails(4);
    QCOMPARE(created.value(QStringLiteral("description")).toString(), QStringLiteral("Details"));
    QCOMPARE(created.value(QStringLiteral("address")).toString(), QStringLiteral("Street"));
    QCOMPARE(created.value(QStringLiteral("color")).toString(), QStringLiteral("#ff123456"));
    QCOMPARE(created.value(QStringLiteral("icon")).toString(), QStringLiteral("special_walking"));
    QCOMPARE(created.value(QStringLiteral("background")).toString(), QStringLiteral("square"));
}

void MapViewTest::filtersFavoritesByNameAndGroup()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    Favorites favorites(directory.filePath(QStringLiteral("favorites.gpx")));
    QVERIFY(favorites.add(QStringLiteral("River walk"), QStringLiteral("Travel"), {24.15, 56.93}));
    QVERIFY(favorites.add(QStringLiteral("City park"), QStringLiteral("Outdoors"), {24.16, 56.94}));
    auto *grouped = favorites.grouped();
    QCOMPARE(grouped->rowCount(), 2);

    favorites.setSearchText(QStringLiteral("RIVER"));
    QCOMPARE(grouped->rowCount(), 1);
    QCOMPARE(grouped->data(grouped->index(0, 0), Qt::UserRole + 1).toString(), QStringLiteral("River walk"));

    favorites.setSearchText(QStringLiteral("outdoor"));
    QCOMPARE(grouped->rowCount(), 1);
    QCOMPARE(grouped->data(grouped->index(0, 0), Qt::UserRole + 1).toString(), QStringLiteral("City park"));

    favorites.setSearchText(QStringLiteral("  "));
    QCOMPARE(grouped->rowCount(), 2);
}

void MapViewTest::filtersFavoritesFromPhone()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    Favorites favorites(directory.filePath(QStringLiteral("favorites.gpx")));
    QVERIFY(favorites.add(QStringLiteral("River walk"), QStringLiteral("Travel"), {24.15, 56.93}));
    QVERIFY(favorites.add(QStringLiteral("City park"), QStringLiteral("Outdoors"), {24.16, 56.94}));

    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("favorites"), QVariant::fromValue(&favorites)},
                                 {QStringLiteral("width"), 390}, {QStringLiteral("height"), 720}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
    QVERIFY(window);
    QVERIFY(QTest::qWaitForWindowActive(window));
    auto *action = window->findChild<QObject *>(QStringLiteral("favoritesAction"));
    QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("favoriteList")));
    auto *list = sceneItem(window->contentItem(), QStringLiteral("favoriteList"));
    QTRY_COMPARE(list->property("count").toInt(), 2);
    QVERIFY(!favorites.importGpx(QUrl(QStringLiteral("https://example.invalid/test.gpx"))));
    auto *error = sceneItem(window->contentItem(), QStringLiteral("favoritesError"));
    QTRY_VERIFY(error && error->isVisible());
    auto *accessibleError = QAccessible::queryAccessibleInterface(error);
    QVERIFY(accessibleError);
    QCOMPARE(accessibleError->role(), QAccessible::AlertMessage);
    QCOMPARE(accessibleError->text(QAccessible::Name), favorites.error());

    auto *search = sceneItem(window->contentItem(), QStringLiteral("favoriteSearch"));
    QVERIFY(search);
    QVERIFY(search->setProperty("text", QStringLiteral("river")));
    QTRY_COMPARE(list->property("count").toInt(), 1);
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("favoriteEntry"))
                && sceneItem(window->contentItem(), QStringLiteral("favoriteEntry"))
                       ->property("name").toString() == QStringLiteral("River walk"));

    QVERIFY(search->setProperty("text", QStringLiteral("OUTDOOR")));
    QTRY_COMPARE(list->property("count").toInt(), 1);
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("favoriteEntry"))
                && sceneItem(window->contentItem(), QStringLiteral("favoriteEntry"))
                       ->property("name").toString() == QStringLiteral("City park"));
    QVERIFY(search->setProperty("text", QString()));
    QTRY_COMPARE(list->property("count").toInt(), 2);
}

void MapViewTest::favoriteGroupDesktopKeyboard()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    Favorites favorites(directory.filePath(QStringLiteral("favorites.gpx")));
    QVERIFY(favorites.add(QStringLiteral("Bridge"), QString(), {24.15, 56.93}));
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("favorites"), QVariant::fromValue(&favorites)},
                                 {QStringLiteral("width"), 1280}, {QStringLiteral("height"), 960}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
    QVERIFY(window && QTest::qWaitForWindowActive(window));
    auto *action = window->findChild<QObject *>(QStringLiteral("favoritesAction"));
    QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
    waitForLayers(window);
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("favoriteGroupHeading")));
    auto *heading = sceneItem(window->contentItem(), QStringLiteral("favoriteGroupHeading"));
    QVERIFY(heading->isVisible() && heading->isEnabled());
    const auto *accessible = QAccessible::queryAccessibleInterface(heading);
    QVERIFY(accessible);
    QCOMPARE(accessible->role(), QAccessible::Button);
    QCOMPARE(accessible->text(QAccessible::Name), QStringLiteral("Favorites"));
    QCOMPARE(accessible->text(QAccessible::Description), QStringLiteral("Edit favorites group"));
    for (int presses = 0; presses < 80 && !heading->hasActiveFocus(); ++presses)
        QTest::keyClick(window, Qt::Key_Tab);
    QVERIFY2(heading->hasActiveFocus(), "Desktop favorite group heading is not reachable with Tab");
    QTest::keyClick(window, Qt::Key_Space);
    auto *dialog = window->findChild<QObject *>(QStringLiteral("editFavoriteGroupDialog"));
    QVERIFY(dialog);
    QTRY_VERIFY(dialog->property("opened").toBool());
    QTest::keyClick(window, Qt::Key_Escape);
    QTRY_VERIFY(!dialog->property("visible").toBool());
    QTRY_VERIFY(heading->hasActiveFocus());
}

void MapViewTest::favoriteGroupActionsKeyboard()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    Favorites favorites(directory.filePath(QStringLiteral("favorites.gpx")));
    QVERIFY(favorites.add(QStringLiteral("Bridge"), QStringLiteral("Walks"), {24.15, 56.93}));
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("favorites"), QVariant::fromValue(&favorites)},
                                 {QStringLiteral("width"), 390}, {QStringLiteral("height"), 720}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
    QVERIFY(window && QTest::qWaitForWindowActive(window));
    auto *action = window->findChild<QObject *>(QStringLiteral("favoritesAction"));
    QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
    waitForLayers(window);
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("favoriteGroupHeading")));
    auto *heading = sceneItem(window->contentItem(), QStringLiteral("favoriteGroupHeading"));
    heading->forceActiveFocus();
    QTest::keyClick(window, Qt::Key_Space);
    auto *sheet = window->findChild<QObject *>(QStringLiteral("favoriteGroupActions"));
    QVERIFY(sheet);
    QTRY_VERIFY(sheet->property("opened").toBool());
    auto *rename = sceneItem(window->contentItem(), QStringLiteral("renameFavoriteGroupAction"));
    QVERIFY(rename && rename->isVisible());
    for (int i = 0; i < 30 && !rename->hasActiveFocus(); ++i)
        QTest::keyClick(window, Qt::Key_Tab);
    QVERIFY2(rename->hasActiveFocus(), "Compact group action Rename is not keyboard reachable");
    QTest::keyClick(window, Qt::Key_Space);
    auto *dialog = window->findChild<QObject *>(QStringLiteral("renameFavoriteGroupDialog"));
    QVERIFY(dialog);
    QTRY_VERIFY(dialog->property("opened").toBool());
    QTest::keyClick(window, Qt::Key_Escape);
    QTRY_VERIFY(!dialog->property("visible").toBool());
    QTRY_VERIFY(sheet->property("opened").toBool());
    QTest::keyClick(window, Qt::Key_Escape);
    QTRY_VERIFY(!sheet->property("visible").toBool());
    QTRY_VERIFY(heading->hasActiveFocus());
}

void MapViewTest::addsFavoriteWithTouch()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    Favorites favorites(directory.filePath(QStringLiteral("favorites.gpx")));
    SearchHistory navigation(directory.filePath(QStringLiteral("navigation.json")), nullptr, nullptr,
                             SearchHistory::Source::Navigation);
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                 {QStringLiteral("favorites"), QVariant::fromValue(&favorites)}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window);
    QVERIFY(QTest::qWaitForWindowExposed(window));
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    int lookupRequests = 0;
    NavigationHistoryRecorder recorder(map->routePlanner(), &navigation,
        [&lookupRequests](const QPointF &, NavigationHistoryRecorder::Completion) { ++lookupRequests; });
    const auto fixture = QUrl::fromLocalFile(QStringLiteral(OSMLIN_TEST_MAP));
    const QPointF location(24.159547, 56.92607);
    map->restoreMaps({fixture}, location, 16);
    QTRY_COMPARE(map->openedMaps(), QList<QUrl>{fixture});
    QTRY_VERIFY(hasMapDetail(mapImage(window)));

    const QPoint position = sceneCenter(map) + QPoint(40, 35);
    auto *touch = QTest::createTouchDevice();
    auto *dialog = window->findChild<QObject *>(QStringLiteral("addFavoriteDialog"));
    QVERIFY(dialog);
    QTest::touchEvent(window, touch).press(0, position, window);
    auto *panel = sceneItem(window->contentItem(), QStringLiteral("placePanel"));
    QVERIFY(panel);
    QTRY_VERIFY(panel->isVisible());
    QTest::touchEvent(window, touch).release(0, position, window);
    auto *primaryActions = sceneItem(panel, QStringLiteral("placePrimaryActions"));
    QVERIFY(primaryActions && primaryActions->isVisible());
    for (const auto *name : {"favoritePlace", "markPlace", "sharePlace", "openPlaceActions"}) {
        auto *action = sceneItem(primaryActions, QString::fromLatin1(name));
        QVERIFY2(action && action->isVisible(), name);
    }
    const QList<QPair<QString, QString>> accessibleActions = {
        {QStringLiteral("favoritePlace"), QStringLiteral("Add favorite")},
        {QStringLiteral("markPlace"), QStringLiteral("Add map marker")},
        {QStringLiteral("sharePlace"), QStringLiteral("Share location")},
        {QStringLiteral("openPlaceActions"), QStringLiteral("Actions")},
    };
    for (const auto &[name, label] : accessibleActions) {
        auto *action = sceneItem(primaryActions, name);
        auto *accessible = QAccessible::queryAccessibleInterface(action);
        QVERIFY(accessible);
        QCOMPARE(accessible->text(QAccessible::Name), label);
        QCOMPARE(accessible->role(), QAccessible::Button);
    }
    const auto selected = panel->property("location").toPointF();
    const auto tap = [&](const QString &name) {
        auto *item = sceneItem(window->contentItem(), name);
        QVERIFY(item && item->isVisible());
        const auto center = sceneCenter(item);
        QTest::touchEvent(window, touch).press(0, center, window);
        QTest::touchEvent(window, touch).release(0, center, window);
    };
    openPlaceActions(window, touch);
    auto *actionsSheet = window->findChild<QObject *>(QStringLiteral("placeActionsSheet"));
    QVERIFY(actionsSheet && actionsSheet->property("opened").toBool());
    QTest::keyClick(window, Qt::Key_Escape);
    QTRY_VERIFY(!actionsSheet->property("opened").toBool());
    QVERIFY(panel->isVisible());
    QVERIFY(panel->setProperty("markersAvailable", false));
    auto *marker = sceneItem(primaryActions, QStringLiteral("markPlace"));
    QVERIFY(marker && marker->isVisible());
    QTRY_VERIFY(!marker->isEnabled());
    QSignalSpy markerRequested(panel, SIGNAL(markerRequested()));
    QVERIFY(markerRequested.isValid());
    tap(QStringLiteral("markPlace"));
    QCOMPARE(markerRequested.size(), 0);
    QVERIFY(panel->setProperty("markersAvailable", true));
    tap(QStringLiteral("togglePlaceDetails"));
    QTRY_VERIFY(panel->property("detailsExpanded").toBool());
    QTRY_COMPARE(panel->height(), qRound(panel->parentItem()->height() * 0.75));
    tap(QStringLiteral("placeSheetHeight"));
    QTRY_COMPARE(panel->height(), panel->parentItem()->height());
    auto *compass = sceneItem(window->contentItem(), QStringLiteral("mapCompass"));
    QVERIFY(compass);
    QTRY_VERIFY(!compass->isVisible());
    tap(QStringLiteral("closePlace"));
    QTRY_VERIFY(!panel->property("detailsExpanded").toBool());
    QTRY_VERIFY(panel->height() < panel->parentItem()->height());
    QVERIFY(panel->isVisible());
    QCOMPARE(panel->property("location").toPointF(), selected);
    QTRY_VERIFY(compass->isVisible());
    auto *coordinateHeader = sceneItem(panel, QStringLiteral("togglePlaceCoordinates"));
    QVERIFY(coordinateHeader && coordinateHeader->isVisible());
    const auto coordinateCenter = sceneCenter(coordinateHeader);
    QTest::touchEvent(window, touch).press(0, coordinateCenter, window);
    QTRY_COMPARE(QGuiApplication::clipboard()->text(), QStringLiteral("%1, %2")
        .arg(selected.y(), 0, 'f', 6).arg(selected.x(), 0, 'f', 6));
    QTest::touchEvent(window, touch).release(0, coordinateCenter, window);
    saveScreenshot(window, QStringLiteral("phone-selected-place.png"));
    tap(QStringLiteral("favoritePlace"));
    QTRY_VERIFY(dialog->property("visible").toBool());
    auto *field = sceneItem(window->contentItem(), QStringLiteral("favoriteName"));
    QVERIFY(field);
    QTRY_VERIFY(field->hasActiveFocus());
    auto *exitConfirmation = dialog->findChild<QObject *>(QStringLiteral("favoriteExitConfirmation"));
    QVERIFY(exitConfirmation);
    auto *missingName = sceneItem(window->contentItem(), QStringLiteral("favoriteMissingName"));
    QVERIFY(missingName);
    QVERIFY(field->setProperty("text", QString()));

    tap(QStringLiteral("backFromFavorite"));
    QTRY_VERIFY(exitConfirmation->property("opened").toBool());
    tap(QStringLiteral("saveFavoriteFromExit"));
    QTRY_VERIFY(!exitConfirmation->property("visible").toBool());
    QTRY_VERIFY(missingName->isVisible());
    QCOMPARE(favorites.rowCount(), 0);
    QVERIFY(dialog->property("visible").toBool());

    QTest::keyClick(window, Qt::Key_Escape);
    QTRY_VERIFY(exitConfirmation->property("opened").toBool());
    tap(QStringLiteral("discardFavorite"));
    QTRY_VERIFY(!dialog->property("visible").toBool());
    QCOMPARE(favorites.rowCount(), 0);

    tap(QStringLiteral("favoritePlace"));
    QTRY_VERIFY(dialog->property("opened").toBool());
    QTRY_VERIFY(field->hasActiveFocus());
    QVERIFY(!missingName->isVisible());
    QTest::keyClick(window, Qt::Key_A, Qt::ControlModifier);
    for (const char key : QByteArray("River walk"))
        QTest::keyClick(window, key);
    QTRY_COMPARE(field->property("text").toString(), QStringLiteral("River walk"));
    auto *descriptionCreate = sceneItem(window->contentItem(), QStringLiteral("favoriteDescription"));
    auto *addressCreate = sceneItem(window->contentItem(), QStringLiteral("favoriteAddress"));
    auto *colorCreate = sceneItem(window->contentItem(), QStringLiteral("favoriteColor"));
    auto *iconCreate = sceneItem(window->contentItem(), QStringLiteral("favoriteIcon"));
    auto *shapeCreate = sceneItem(window->contentItem(), QStringLiteral("favoriteShape"));
    auto *createScroll = sceneItem(window->contentItem(), QStringLiteral("addFavoriteScroll"));
    QVERIFY(descriptionCreate && addressCreate && colorCreate && iconCreate && shapeCreate && createScroll);
    QVERIFY(descriptionCreate->setProperty("text", QStringLiteral("Riverside")));
    tap(QStringLiteral("favoriteAddress"));
    QTRY_VERIFY(addressCreate->hasActiveFocus());
    for (const char key : QByteArray("River Road"))
        QTest::keyClick(window, key);
    QTRY_COMPARE(addressCreate->property("text").toString(), QStringLiteral("River Road"));
    QVERIFY(colorCreate->setProperty("text", QStringLiteral("#445566")));
    QVERIFY(iconCreate->setProperty("text", QStringLiteral("special_walking")));
    auto *createFlickable = createScroll->property("contentItem").value<QQuickItem *>();
    QVERIFY(createFlickable);
    auto *save = sceneItem(window->contentItem(), QStringLiteral("saveFavorite"));
    QVERIFY(save);
    window->setHeight(520);
    QTRY_VERIFY(createFlickable->property("contentHeight").toDouble() > createFlickable->height());
    waitForLayers(window);
    const auto fixedSavePosition = sceneCenter(save);
    QVERIFY(fixedSavePosition.y() > sceneCenter(createFlickable).y());
    QVERIFY(window->geometry().translated(-window->position()).contains(fixedSavePosition));
    QVERIFY(createFlickable->setProperty("contentY", createFlickable->property("contentHeight").toDouble()
                                                    - createFlickable->height()));
    waitForLayers(window);
    QCOMPARE(sceneCenter(save), fixedSavePosition);
    tap(QStringLiteral("favoriteShape"));
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("favoriteCreateShape-2")));
    waitForLayers(window);
    tap(QStringLiteral("favoriteCreateShape-2"));
    QTRY_COMPARE(shapeCreate->property("currentIndex").toInt(), 2);
    tap(QStringLiteral("cancelFavorite"));
    QTRY_VERIFY(exitConfirmation->property("opened").toBool());
    saveScreenshot(window, QStringLiteral("phone-favorite-exit-confirmation.png"));
    tap(QStringLiteral("keepEditingFavorite"));
    QTRY_VERIFY(!exitConfirmation->property("visible").toBool());
    QVERIFY(dialog->property("visible").toBool());
    QCOMPARE(field->property("text").toString(), QStringLiteral("River walk"));
    QCOMPARE(favorites.rowCount(), 0);
    tap(QStringLiteral("cancelFavorite"));
    QTRY_VERIFY(exitConfirmation->property("opened").toBool());
    tap(QStringLiteral("saveFavoriteFromExit"));
    QTRY_COMPARE(favorites.rowCount(), 1);
    QCOMPARE(favorites.favoriteDetails(0).value(QStringLiteral("address")).toString(), QStringLiteral("River Road"));
    QCOMPARE(favorites.favoriteDetails(0).value(QStringLiteral("background")).toString(), QStringLiteral("square"));
    QTRY_VERIFY(!dialog->property("visible").toBool());
    window->setHeight(720);

    auto *action = window->findChild<QObject *>(QStringLiteral("favoritesAction"));
    QVERIFY(action);
    QVERIFY(QMetaObject::invokeMethod(action, "trigger"));
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("favoriteEntry")));
    waitForLayers(window);
    auto *heading = sceneItem(window->contentItem(), QStringLiteral("favoriteGroupHeading"));
    QVERIFY(heading && heading->isVisible() && heading->isEnabled());
    const auto *accessibleHeading = QAccessible::queryAccessibleInterface(heading);
    QVERIFY(accessibleHeading);
    QCOMPARE(accessibleHeading->role(), QAccessible::Button);
    QCOMPARE(accessibleHeading->text(QAccessible::Name), QStringLiteral("Favorites"));
    QCOMPARE(accessibleHeading->text(QAccessible::Description), QStringLiteral("Favorites group actions"));
    QVERIFY(QTest::qWaitForWindowActive(window));
    for (int presses = 0; presses < 80 && !heading->hasActiveFocus(); ++presses)
        QTest::keyClick(window, Qt::Key_Tab);
    QVERIFY2(heading->hasActiveFocus(), "Favorite group heading is not reachable with Tab");
    QTest::keyClick(window, Qt::Key_Space);
    auto *groupActions = window->findChild<QObject *>(QStringLiteral("favoriteGroupActions"));
    QVERIFY(groupActions);
    QTRY_VERIFY(groupActions->property("opened").toBool());
    tap(QStringLiteral("favoriteGroupShowOnMap"));
    QTRY_VERIFY(!favorites.groupVisible(favorites.groups().constFirst()));
    tap(QStringLiteral("favoriteGroupShowOnMap"));
    QTRY_VERIFY(favorites.groupVisible(favorites.groups().constFirst()));
    QTest::keyClick(window, Qt::Key_Escape);
    QTRY_VERIFY(!groupActions->property("visible").toBool());
    QTRY_VERIFY(heading->hasActiveFocus());
    tap(QStringLiteral("favoriteGroupHeading"));
    QTRY_VERIFY(groupActions->property("opened").toBool());
    tap(QStringLiteral("editFavoriteGroupAppearanceAction"));
    auto *edit = window->findChild<QObject *>(QStringLiteral("editFavoriteGroupDialog"));
    QVERIFY(edit);
    QTRY_VERIFY(edit->property("opened").toBool());
    auto *name = sceneItem(window->contentItem(), QStringLiteral("favoriteGroupName"));
    QVERIFY(name);
    QVERIFY(name->setProperty("text", QStringLiteral("Walks")));
    auto *icon = sceneItem(window->contentItem(), QStringLiteral("favoriteGroupIcon"));
    QVERIFY(icon);
    QVERIFY(icon->setProperty("text", QStringLiteral("special_walking")));
    saveScreenshot(window, QStringLiteral("phone-favorite-group-appearance.png"));
    tap(QStringLiteral("favoriteGroupVisible"));
    tap(QStringLiteral("saveFavoriteGroup"));
    QTRY_VERIFY(!edit->property("visible").toBool());
    QCOMPARE(favorites.groups(), QStringList{QStringLiteral("Walks")});
    QCOMPARE(favorites.groupIcon(QStringLiteral("Walks")), QStringLiteral("special_walking"));
    QVERIFY(!favorites.groupVisible(QStringLiteral("Walks")));
    waitForLayers(window);
    tap(QStringLiteral("editFavorite"));
    auto *editPoint = window->findChild<QObject *>(QStringLiteral("editFavoriteDialog"));
    QVERIFY(editPoint);
    QTRY_VERIFY(editPoint->property("visible").toBool());
    auto *title = sceneItem(window->contentItem(), QStringLiteral("editFavoriteName"));
    QVERIFY(title);
    QCOMPARE(title->property("text").toString(), QStringLiteral("River walk"));
    QVERIFY(title->setProperty("text", QStringLiteral("Riverside walk")));
    auto *description = sceneItem(window->contentItem(), QStringLiteral("editFavoriteDescription"));
    QVERIFY(description);
    QVERIFY(description->setProperty("text", QStringLiteral("Path along the river")));
    auto *pointColor = sceneItem(window->contentItem(), QStringLiteral("editFavoriteColor"));
    auto *pointIcon = sceneItem(window->contentItem(), QStringLiteral("editFavoriteIcon"));
    QVERIFY(pointColor && pointIcon);
    QVERIFY(pointColor->setProperty("text", QStringLiteral("#445566")));
    QVERIFY(pointIcon->setProperty("text", QStringLiteral("special_walking")));
    auto *shape = sceneItem(window->contentItem(), QStringLiteral("editFavoriteShape"));
    auto *scroll = sceneItem(window->contentItem(), QStringLiteral("editFavoriteScroll"));
    QVERIFY(shape && scroll);
    auto *flickable = scroll->property("contentItem").value<QQuickItem *>();
    QVERIFY(flickable);
    QVERIFY(flickable->setProperty("contentY", qMax(0.0, flickable->property("contentHeight").toDouble()
                                                       - flickable->height())));
    QTRY_VERIFY(scroll->contains(scroll->mapFromScene(sceneCenter(shape))));
    waitForLayers(window);
    tap(QStringLiteral("editFavoriteShape"));
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("editFavoriteShape-octagon")));
    waitForLayers(window);
    tap(QStringLiteral("editFavoriteShape-octagon"));
    QTRY_COMPARE(shape->property("currentValue").toString(), QStringLiteral("octagon"));
    saveScreenshot(window, QStringLiteral("phone-edit-favorite.png"));
    tap(QStringLiteral("saveEditedFavorite"));
    QTRY_VERIFY(!editPoint->property("visible").toBool());
    QCOMPARE(favorites.favoriteDetails(0).value(QStringLiteral("description")).toString(),
             QStringLiteral("Path along the river"));
    QCOMPARE(favorites.favoriteDetails(0).value(QStringLiteral("background")).toString(),
             QStringLiteral("octagon"));
    QCOMPARE(favorites.favoriteDetails(0).value(QStringLiteral("color")).toString(),
             QStringLiteral("#ff445566"));
    saveScreenshot(window, QStringLiteral("phone-favorites.png"));
    auto *entry = sceneItem(window->contentItem(), QStringLiteral("favoriteEntry"));
    QVERIFY(entry);
    const auto favorite = entry->property("location").toPointF();
    QVERIFY(QLineF(location, favorite).length() > 0.00001);
    auto *favoritesPage = window->findChild<QObject *>(QStringLiteral("favoritesPage"));
    QVERIFY(favoritesPage);
    auto *planner = map->routePlanner();
    planner->beginTo(location, {});
    planner->choosePoint(location + QPointF(0.001, 0.001));
    QTRY_VERIFY(planner->state() == RoutePlanner::Ready || planner->state() == RoutePlanner::Failed);
    auto *menu = favoritesPage->findChild<QObject *>(QStringLiteral("favoriteRouteMenu"));
    QVERIFY(menu);
    tap(QStringLiteral("favoriteRouteActions"));
    QTRY_VERIFY(menu->property("opened").toBool());
    auto *content = menu->property("contentItem").value<QQuickItem *>();
    QVERIFY(content);
    auto *intermediate = sceneItem(content, QStringLiteral("favoriteRouteIntermediate"));
    QVERIFY(intermediate && intermediate->isVisible() && intermediate->window());
    const auto stop = sceneCenter(intermediate);
    auto *menuWindow = intermediate->window();
    QTest::touchEvent(menuWindow, touch).press(0, stop, menuWindow);
    QTest::touchEvent(menuWindow, touch).release(0, stop, menuWindow);
    QTRY_COMPARE(planner->stops(), QList<QPointF>{favorite});
    planner->clear();
    waitForLayers(window);
    QVERIFY(QMetaObject::invokeMethod(action, "trigger"));
    waitForLayers(window);
    entry = sceneItem(window->contentItem(), QStringLiteral("favoriteEntry"));
    QVERIFY(entry);
    QTest::touchEvent(window, touch).press(0, sceneCenter(entry), window);
    QTest::touchEvent(window, touch).release(0, sceneCenter(entry), window);
    QTRY_VERIFY(QLineF(map->center(), favorite).length() < 0.00001);
    waitForLayers(window);
    QTRY_VERIFY(panel->isVisible());
    QCOMPARE(sceneItem(panel, QStringLiteral("placeName"))->property("text").toString(),
             QStringLiteral("Riverside walk"));
    auto *share = sceneItem(window->contentItem(), QStringLiteral("sharePlace"));
    QVERIFY(share);
    revealControl(share);
    tap(QStringLiteral("sharePlace"));
    auto *shareDialog = panel->findChild<QObject *>(QStringLiteral("sharePlaceDialog"));
    QVERIFY(shareDialog);
    QTRY_VERIFY(shareDialog->property("opened").toBool());
    QTRY_VERIFY(!window->grabWindow().isNull());
    tap(QStringLiteral("copyPlaceName"));
    QTRY_VERIFY(!shareDialog->property("opened").toBool());
    QTRY_COMPARE(QGuiApplication::clipboard()->text(), QStringLiteral("Riverside walk"));
    tap(QStringLiteral("sharePlace"));
    QTRY_VERIFY(shareDialog->property("opened").toBool());
    QTRY_VERIFY(!window->grabWindow().isNull());
    tap(QStringLiteral("copyPlaceAddress"));
    QTRY_VERIFY(!shareDialog->property("opened").toBool());
    QTRY_COMPARE(QGuiApplication::clipboard()->text(), QStringLiteral("River Road"));
    auto *routeTo = sceneItem(window->contentItem(), QStringLiteral("routeToPlace"));
    QVERIFY(routeTo);
    QVERIFY(navigation.clear());
    lookupRequests = 0;
    revealControl(routeTo);
    tap(QStringLiteral("routeToPlace"));
    QTRY_COMPARE(map->routePlanner()->state(), RoutePlanner::PickStart);
    QCOMPARE(lookupRequests, 0);
    QCOMPARE(navigation.count(), 1);
    SearchHistory reopenedNavigation(directory.filePath(QStringLiteral("navigation.json")), nullptr, nullptr,
                                     SearchHistory::Source::Navigation);
    QCOMPARE(reopenedNavigation.count(), 1);
    QCOMPARE(reopenedNavigation.data(reopenedNavigation.index(0), Qt::UserRole + 1).toString(),
             QStringLiteral("Riverside walk"));
    QTRY_VERIFY(!panel->isVisible());
    const auto start = sceneCenter(map) - QPoint(75, 65);
    QTest::touchEvent(window, touch).press(0, start, window);
    QTest::touchEvent(window, touch).release(0, start, window);
    QTRY_COMPARE(map->routePlanner()->state(), RoutePlanner::Ready);
    QVERIFY(QLineF(map->routePlanner()->points().constLast(), favorite).length() < 0.005);
}
