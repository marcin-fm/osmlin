#include <OsmAndCore/QtExtensions.h>

#include "MapViewTest.h"
#include "SavedPlaceSelectionTest.h"
#include "mapview/TestSupport.h"
#include "mapview/CheckedTouch.h"
#include "mapview/search/ClearActionGeometry.h"
#include "mapview/MainWindow.h"
#include "mapview/places/FavoriteAccessibility.h"
#include "map/MapView.h"
#include "places/MapMarkers.h"
#include "places/Favorites.h"
#include "search/NavigationHistoryRecorder.h"

#include <QByteArray>
#include <QAccessible>
#include <QClipboard>
#include <QDateTime>
#include <QFile>
#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QSignalSpy>
#include <QScopeGuard>
#include <QTemporaryDir>
#include <QTranslator>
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
}

void SavedPlaceSelectionTest::rejectsFavoriteUnderRegularFile()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QFile source(directory.filePath(QStringLiteral("android.gpx")));
    QVERIFY(source.open(QIODevice::WriteOnly));
    source.close();
    Favorites unwritable(source.fileName() + QStringLiteral("/favorites.gpx"));
    QVERIFY(!unwritable.add(QStringLiteral("Lunch"), {}, {24.15, 56.93}));
    QCOMPARE(unwritable.rowCount(), 0);
}

void SavedPlaceSelectionTest::rejectsEditOfRemovedCoincidentFavorite()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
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
}

void SavedPlaceSelectionTest::importsLegacyParkingReminder()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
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
    QTest::addColumn<bool>("landscape");
    QTest::newRow("set-and-remove") << false << false;
    QTest::newRow("calendar-export") << true << false;
    QTest::newRow("landscape") << false << true;
}

static void tapParkingAction(QQuickWindow *window, QPointingDevice *touch)
{
    openPlaceActions(window, touch);
    if (QTest::currentTestFailed())
        return;
    auto *sheet = window->findChild<QObject *>(QStringLiteral("placeActionsSheet"));
    QVERIFY(sheet && sheet->property("opened").toBool());
    auto *content = qvariant_cast<QQuickItem *>(sheet->property("contentItem"));
    QVERIFY(content);
    auto *action = sceneItem(content, QStringLiteral("parkingPlace"));
    QVERIFY(action && action->isVisible() && action->isEnabled());
    revealControl(action);
    QSignalSpy clicked(action, SIGNAL(clicked()));
    QVERIFY(clicked.isValid());
    QVERIFY(CheckedTouch::tapControl(window, touch, action));
    QTRY_COMPARE(clicked.count(), 1);
    QTRY_VERIFY(!sheet->property("opened").toBool());
}

template<typename Find>
static void openParkingEditor(QQuickWindow *window, MapView *map, QPointingDevice *touch,
                              const Find &item)
{
    const auto position = QPoint(window->width() / 2 + 40, window->height() / 2 + 35);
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
    tapParkingAction(window, touch);
    if (QTest::currentTestFailed())
        return;
    QTRY_VERIFY(!actionsSheet->property("opened").toBool());
    QTRY_VERIFY(item("limitedParking") && item("limitedParking")->isVisible());
}

void MapViewTest::managesParkingWithTouch()
{
    QFETCH(bool, exportReminder);
    QFETCH(bool, landscape);
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    Favorites favorites(directory.filePath(QStringLiteral("favorites.gpx")));
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("width"), landscape ? 360 : 390}, {QStringLiteral("height"), landscape ? 580 : 720},
                                          {QStringLiteral("favorites"), QVariant::fromValue(&favorites)}});
    QVERIFY(window);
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
        if (!control || !control->isVisible() || !control->isEnabled())
            return false;
        const auto center = sceneCenter(control);
        QTest::touchEvent(window, touch).press(0, center, window);
        QTest::touchEvent(window, touch).release(0, center, window);
        return true;
    };
    if (landscape) {
        window->resize(640, 1000);
        QTRY_COMPARE(window->height(), 1000);
    }
    openParkingEditor(window, map, touch, item);
    if (QTest::currentTestFailed())
        return;
    auto *parkingDialog = window->findChild<QObject *>(QStringLiteral("parkingDialog"));
    QVERIFY(parkingDialog);
    QSignalSpy parkingClosed(parkingDialog, SIGNAL(closed()));
    QVERIFY(parkingClosed.isValid());
    QVERIFY(tap("limitedParking"));
    QTRY_VERIFY(item("parkingMinutes") && item("parkingMinutes")->isVisible());
    auto *picker = window->findChild<QObject *>(QStringLiteral("parkingReminderExport"));
    QVERIFY(picker);
    if (exportReminder) {
        constexpr int dontUseNativeDialog = 0x00000008;
        QVERIFY(picker->setProperty("options", dontUseNativeDialog));
        QVERIFY(picker->setProperty("currentFolder", QUrl::fromLocalFile(directory.path())));
        QTRY_VERIFY(item("exportParkingReminder") && item("exportParkingReminder")->isVisible());
        window->grabWindow();
        QVERIFY(tap("exportParkingReminder"));
        QTRY_VERIFY(item("exportParkingReminder")->property("checked").toBool());
    }
    if (landscape) {
        auto *scroll = item("parkingScroll");
        QVERIFY(scroll);
        QTRY_VERIFY(scroll->height() > 0);
        auto *dialog = window->findChild<QObject *>(QStringLiteral("parkingDialog"));
        QVERIFY(dialog);
        QTRY_VERIFY(dialog->property("opened").toBool());
        QVERIFY(dialog->property("modal").toBool());
        QTest::qWait(500);
        auto *underlyingClose = item("closePlace");
        QVERIFY(underlyingClose && underlyingClose->isVisible());
        QSignalSpy underlyingClicked(underlyingClose, SIGNAL(clicked()));
        QVERIFY(underlyingClicked.isValid());
        const auto closePosition = sceneCenter(underlyingClose);
        auto *popupItem = qvariant_cast<QQuickItem *>(dialog->property("contentItem"));
        QVERIFY(popupItem);
        auto *popupBounds = popupItem->parentItem();
        QVERIFY(popupBounds);
        QVERIFY(!popupBounds->contains(popupBounds->mapFromScene(closePosition)));
        QVERIFY(underlyingClose->contains(underlyingClose->mapFromScene(closePosition)));
        saveScreenshot(window, QStringLiteral("parking-modal-blocking.png"));
        QTest::touchEvent(window, touch).press(0, closePosition, window);
        QTest::touchEvent(window, touch).release(0, closePosition, window);
        QTest::qWait(300);
        QCOMPARE(underlyingClicked.count(), 0);
        QVERIFY(item("placePanel")->isVisible());
        if (!dialog->property("opened").toBool()) {
            QTRY_COMPARE(parkingClosed.count(), 1);
            tapParkingAction(window, touch);
            if (QTest::currentTestFailed())
                return;
            QTRY_VERIFY(dialog->property("opened").toBool());
        }
        const auto findCancel = [](const auto &self, QQuickItem *parent) -> QQuickItem * {
            if (parent->isVisible() && parent->property("text").toString() == QStringLiteral("Cancel")
                && parent->metaObject()->indexOfSignal("clicked()") >= 0)
                return parent;
            for (auto *child : parent->childItems())
                if (auto *found = self(self, child))
                    return found;
            return nullptr;
        };
        auto *cancel = findCancel(findCancel, window->contentItem());
        QVERIFY(cancel);
        QSignalSpy cancelClicked(cancel, SIGNAL(clicked()));
        QVERIFY(cancelClicked.isValid());
        QPointF cancelCenter;
        QVERIFY(CheckedTouch::centerVisibleThroughClips(cancel, cancelCenter));
        const int closesBeforeCancel = parkingClosed.count();
        QVERIFY(CheckedTouch::tapControl(window, touch, cancel));
        QTRY_COMPARE(cancelClicked.count(), 1);
        QTRY_VERIFY(!dialog->property("visible").toBool());
        QTRY_COMPARE(parkingClosed.count(), closesBeforeCancel + 1);
        QVERIFY(favorites.parking().isEmpty());
        QTest::touchEvent(window, touch).press(0, closePosition, window);
        QTest::touchEvent(window, touch).release(0, closePosition, window);
        QTRY_COMPARE(underlyingClicked.count(), 1);
        QTRY_VERIFY(!item("placePanel")->isVisible());
        window->resize(360, 580);
        QTRY_COMPARE(window->height(), 580);
        openParkingEditor(window, map, touch, item);
        if (QTest::currentTestFailed())
            return;
        QTRY_VERIFY(dialog->property("visible").toBool());
        QTRY_VERIFY(!item("limitedParking")->property("checked").toBool());
        QVERIFY(tap("limitedParking"));
        QTRY_VERIFY(item("parkingMinutes") && item("parkingMinutes")->isVisible());
        window->resize(580, 258);
        QTRY_COMPARE(window->height(), 258);
        window->resize(580, 180);
        QTRY_COMPARE(window->height(), 180);
        auto *flick = qvariant_cast<QObject *>(scroll->property("contentItem"));
        QVERIFY(flick);
        QTRY_VERIFY(flick->property("contentHeight").toReal() > flick->property("height").toReal());
        const qreal beforeScroll = flick->property("contentY").toReal();
        QTest::qWait(500);
        saveScreenshot(window, QStringLiteral("parking-landscape-initial.png"));
        const auto center = sceneCenter(scroll);
        const auto start = center + QPoint(0, int(scroll->height() / 3));
        const auto end = center - QPoint(0, int(scroll->height() / 3));
        QTest::touchEvent(window, touch).press(0, start, window);
        QTest::touchEvent(window, touch).move(0, (start + end) / 2, window);
        QTest::qWait(30);
        QTest::touchEvent(window, touch).move(0, end, window);
        QTest::touchEvent(window, touch).release(0, end, window);
        QTRY_VERIFY(flick->property("contentY").toReal() > beforeScroll);
        QPointF saveCenter;
        for (int attempt = 0; attempt < 4
             && !CheckedTouch::centerVisibleThroughClips(item("saveParking"), saveCenter); ++attempt) {
            QTest::touchEvent(window, touch).press(0, start, window);
            QTest::touchEvent(window, touch).move(0, (start + end) / 2, window);
            QTest::qWait(30);
            QTest::touchEvent(window, touch).move(0, end, window);
            QTest::touchEvent(window, touch).release(0, end, window);
            QTest::qWait(300);
        }
        QTRY_VERIFY(!flick->property("moving").toBool());
        QVERIFY(CheckedTouch::centerVisibleThroughClips(item("saveParking"), saveCenter));
        saveScreenshot(window, QStringLiteral("parking-landscape-scrolled.png"));
    }
    const int closesBeforeSave = parkingClosed.count();
    QVERIFY(tap("saveParking"));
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
    auto *panel = item("placePanel");
    auto *countdown = window->findChild<QObject *>(QStringLiteral("parkingCountdownPresenter"));
    QVERIFY(countdown);
    QTRY_VERIFY(countdown->property("text").toString().contains(QStringLiteral("Pick up by")));
    const auto pickup = favorites.parking().value(QStringLiteral("pickup")).toDateTime().toMSecsSinceEpoch();
    QVERIFY(panel->setProperty("parkingNow", double(pickup - 120000)));
    QTRY_VERIFY(countdown->property("text").toString().contains(QStringLiteral("2 min left")));
    QVERIFY(panel->setProperty("parkingNow", double(pickup + 120000)));
    QTRY_VERIFY(countdown->property("text").toString().contains(QStringLiteral("2 min overdue")));
    QVERIFY(panel->setProperty("parkingNow", double(pickup)));
    QTRY_VERIFY(countdown->property("text").toString().contains(QStringLiteral("0 min left")));
    auto *action = window->findChild<QObject *>(QStringLiteral("parkingAction"));
    QVERIFY(action && action->property("visible").toBool());
    QTRY_VERIFY(!parkingDialog->property("opened").toBool());
    QTRY_COMPARE(parkingClosed.count(), closesBeforeSave + 1);
    tapParkingAction(window, touch);
    if (QTest::currentTestFailed())
        return;
    QTRY_VERIFY(item("saveParking") && item("saveParking")->isVisible());
    QPointF removeCenter;
    QTRY_VERIFY(CheckedTouch::centerVisibleThroughClips(item("saveParking"), removeCenter));
    QVERIFY(tap("saveParking"));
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
    auto *window = loadMainWindow(engine, {{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                          {QStringLiteral("favorites"), QVariant::fromValue(&favorites)}});
    QVERIFY(window);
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
    const auto fileName = [] { return fileNameTextField(PickerWindows::All); };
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
    auto *save = visibleItemWithText(dialogWindow, QStringLiteral("Save"));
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

static void seedLinkedFavorites(Favorites &favorites, MapMarkers &markers,
                                const QString &group, const QString &personal)
{
    QVERIFY(favorites.add(QStringLiteral("Bridge"), group, {24.15, 56.93}));
    QVERIFY(favorites.add(QStringLiteral("Harbor"), group, {24.17, 56.94}));
    QVERIFY(favorites.add(QStringLiteral("Shop"), personal, {24.16, 56.95}));
    QVERIFY(favorites.setParking({24.16, 56.94}, 0));
    QVERIFY(markers.setFavoriteGroupEnabled(group, true));
}

static bool obstructGroupStore(const QString &path)
{
    return QFile::rename(path, path + QStringLiteral(".saved")) && QDir().mkdir(path);
}

static bool restoreGroupStore(const QString &path)
{
    return QDir().rmdir(path) && QFile::rename(path + QStringLiteral(".saved"), path);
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
    seedLinkedFavorites(favorites, markers, group, personal);
    if (QTest::currentTestFailed())
        return;
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("favorites"), QVariant::fromValue(&favorites)},
                                          {QStringLiteral("width"), 390}, {QStringLiteral("height"), 720}});
    QVERIFY(window);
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
    QVERIFY(obstructGroupStore(favoritesPath));
    tap("confirmFavoriteMove");
    auto *moveError = sceneItem(window->contentItem(), QStringLiteral("moveFavoriteError"));
    QTRY_VERIFY(moveError && moveError->isVisible());
    auto *accessibleMoveError = QAccessible::queryAccessibleInterface(moveError);
    QVERIFY(accessibleMoveError);
    QCOMPARE(accessibleMoveError->role(), QAccessible::AlertMessage);
    QCOMPARE(accessibleMoveError->text(QAccessible::Name), favorites.error());
    QCOMPARE(favorites.favoriteDetails(0).value(QStringLiteral("group")).toString(), group);
    QCOMPARE(markers.rowCount(), 2);
    QVERIFY(restoreGroupStore(favoritesPath));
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
    QVERIFY(obstructGroupStore(markersPath));
    tap("saveFavoriteGroup");
    QTRY_VERIFY(!edit->property("visible").toBool());
    QCOMPARE(markers.favoriteGroups(), QStringList{QStringLiteral("Renamed walks")});
    QCOMPARE(markers.rowCount(), 2);
    QVERIFY(!markers.error().isEmpty());
    QVERIFY(restoreGroupStore(markersPath));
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
    QVERIFY(obstructGroupStore(favoritesPath));
    tap("confirmDeleteFavoriteGroup");
    auto *deleteError = sceneItem(window->contentItem(), QStringLiteral("deleteFavoriteGroupError"));
    QTRY_VERIFY(deleteError && deleteError->isVisible());
    auto *accessibleDeleteError = QAccessible::queryAccessibleInterface(deleteError);
    QVERIFY(accessibleDeleteError);
    QCOMPARE(accessibleDeleteError->role(), QAccessible::AlertMessage);
    QCOMPARE(accessibleDeleteError->text(QAccessible::Name), favorites.error());
    QCOMPARE(favorites.removableGroupCount(QStringLiteral("Renamed walks")), 2);
    QCOMPARE(markers.rowCount(), 2);
    QVERIFY(restoreGroupStore(favoritesPath));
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

static void editTrailAndCheckOverrides(Favorites &reopened, const QString &path,
                                       const QString &home, const QString &outings)
{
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
    QVERIFY(persisted && persisted->points.size() >= 4);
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

static void moveFavoriteBetweenGroups(const QString &path, const QString &home,
                                       const QString &travel, const QString &outings)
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

void MapViewTest::managesFavoriteGroups()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto path = directory.filePath(QStringLiteral("favorites.gpx"));
    const auto home = QStringLiteral("Home");
    const auto travel = QStringLiteral("Travel");
    const auto outings = QStringLiteral("Outings");
    moveFavoriteBetweenGroups(path, home, travel, outings);
    if (QTest::currentTestFailed())
        return;

    Favorites restored(path);
    QCOMPARE(restored.groups(), QStringList({home, outings}));
    QCOMPARE(restored.groupColor(outings), QColor(QStringLiteral("#123abc")));
    QVERIFY(!restored.groupVisible(outings));
    QCOMPARE(restored.mapLocations()->getVisibleFavoriteLocationsCount(), 2u);
    auto document = OsmAnd::GpxDocument::loadFrom(path);
    QVERIFY(document && document->points.size() >= 3);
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
    QVERIFY(document && document->points.size() >= 3);
    QCOMPARE(document->points.at(2)->getValues().value(QStringLiteral("icon")).toString(),
             QStringLiteral("special_star"));
    QCOMPARE(document->points.at(2)->getValues().value(QStringLiteral("background")).toString(),
             QStringLiteral("circle"));
    QVERIFY(reopened.editGroupAppearance(outings, outings, QStringLiteral("#318060"),
                                          icon, shape, true, true));
    document = OsmAnd::GpxDocument::loadFrom(path);
    QVERIFY(document && document->points.size() >= 3);
    QCOMPARE(document->points.at(2)->getValues().value(QStringLiteral("icon")).toString(), icon);
    QCOMPARE(document->points.at(2)->getValues().value(QStringLiteral("background")).toString(), shape);

    editTrailAndCheckOverrides(reopened, path, home, outings);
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
    auto *window = loadMainWindow(engine, {{QStringLiteral("favorites"), QVariant::fromValue(&favorites)},
                                          {QStringLiteral("width"), 390}, {QStringLiteral("height"), 720}});
    QVERIFY(window);
    auto *action = window->findChild<QObject *>(QStringLiteral("favoritesAction"));
    QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
    waitForLayers(window);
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
    auto *clear = sceneItem(window->contentItem(), QStringLiteral("clearSearchAction"));
    QTRY_VERIFY(clear && clear->isVisible());
    auto *accessibleClear = QAccessible::queryAccessibleInterface(clear);
    QVERIFY(accessibleClear);
    QCOMPARE(accessibleClear->role(), QAccessible::Button);
    QCOMPARE(accessibleClear->text(QAccessible::Name), QStringLiteral("Clear search"));
    {
        class ClearTranslator final : public QTranslator {
        public:
            QString translate(const char *, const char *source, const char *, int) const override {
                return QByteArray(source) == "Clear search" ? QStringLiteral("Suche löschen") : QString();
            }
            bool isEmpty() const override { return false; }
        } translator;
        QVERIFY(QCoreApplication::installTranslator(&translator));
        const auto removeTranslator = qScopeGuard([&] { QCoreApplication::removeTranslator(&translator); });
        engine.retranslate();
        QTRY_COMPARE(accessibleClear->text(QAccessible::Name), QStringLiteral("Suche löschen"));
    }
    engine.retranslate();
    QTRY_COMPARE(accessibleClear->text(QAccessible::Name), QStringLiteral("Clear search"));
    QVERIFY(accessibleClear->actionInterface());
    accessibleClear->actionInterface()->doAction(QAccessibleActionInterface::pressAction());
    QTRY_COMPARE(search->property("text").toString(), QString());
    QTRY_VERIFY(search->hasActiveFocus());
    QVERIFY(!clear->isVisible());
    QTRY_COMPARE(list->property("count").toInt(), 2);
    auto *touch = QTest::createTouchDevice();
    {
        const auto direction = QGuiApplication::layoutDirection();
        QVERIFY(search->setProperty("text", QStringLiteral("a long favorite query that fills the search field")));
        qInfo() << "application layout direction" << direction;
        saveScreenshot(window, direction == Qt::RightToLeft ? QStringLiteral("favorites-clear-rtl.png")
                                                           : QStringLiteral("favorites-clear-ltr.png"));
        for (const bool right : {false, true}) {
            QVERIFY(search->setProperty("text", QStringLiteral("a long favorite query that fills the search field")));
            QTRY_VERIFY(clear->isVisible());
            ClearActionGeometry::tapEdge(window, touch, clear, right);
            QVERIFY(!QTest::currentTestFailed());
            QTRY_COMPARE(search->property("text").toString(), QString());
            QTRY_VERIFY(search->hasActiveFocus());
            ClearActionGeometry::verifyInsetAfterClear(search, clear, direction == Qt::RightToLeft);
            QTest::qWait(300);
            ClearActionGeometry::verifyInsetAfterClear(search, clear, direction == Qt::RightToLeft);
        }
        QVERIFY(search->setProperty("text", QStringLiteral("a long favorite query that fills the search field")));
        QTRY_VERIFY(clear->isVisible());
        ClearActionGeometry::verify(window, search, clear, true, direction == Qt::RightToLeft);
        QTest::qWait(300);
        ClearActionGeometry::verify(window, search, clear, true, direction == Qt::RightToLeft);
        QVERIFY(!QTest::currentTestFailed());
    }
}

void MapViewTest::favoriteGroupDesktopKeyboard()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    Favorites favorites(directory.filePath(QStringLiteral("favorites.gpx")));
    QVERIFY(favorites.add(QStringLiteral("Bridge"), QString(), {24.15, 56.93}));
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("favorites"), QVariant::fromValue(&favorites)},
                                          {QStringLiteral("width"), 1280}, {QStringLiteral("height"), 960}});
    QVERIFY(window);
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
    auto *window = loadMainWindow(engine, {{QStringLiteral("favorites"), QVariant::fromValue(&favorites)},
                                          {QStringLiteral("width"), 390}, {QStringLiteral("height"), 720}});
    QVERIFY(window);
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
    auto *count = sceneItem(window->contentItem(), QStringLiteral("favoriteGroupCount"));
    QVERIFY(count && count->isVisible());
    QCOMPARE(count->property("text").toString(), QStringLiteral("1 favorite"));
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

    QVERIFY(favorites.add(QStringLiteral("Harbor"), QStringLiteral("Walks"), {24.17, 56.94}));
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("favoriteGroupHeading")));
    sceneItem(window->contentItem(), QStringLiteral("favoriteGroupHeading"))->forceActiveFocus();
    QTest::keyClick(window, Qt::Key_Space);
    QTRY_VERIFY(sheet->property("opened").toBool());
    QCOMPARE(count->property("text").toString(), QStringLiteral("2 favorites"));
    auto *remove = sceneItem(window->contentItem(), QStringLiteral("deleteFavoriteGroupAction"));
    QVERIFY(remove && remove->isVisible());
    remove->forceActiveFocus();
    QTest::keyClick(window, Qt::Key_Space);
    auto *confirm = window->findChild<QObject *>(QStringLiteral("deleteFavoriteGroupDialog"));
    QVERIFY(confirm);
    QTRY_VERIFY(confirm->property("opened").toBool());
    auto *prompt = sceneItem(window->contentItem(), QStringLiteral("deleteFavoriteGroupPrompt"));
    QVERIFY(prompt && prompt->isVisible());
    QCOMPARE(prompt->property("text").toString(), QStringLiteral("Remove 2 favorites from “Walks”?"));
}
