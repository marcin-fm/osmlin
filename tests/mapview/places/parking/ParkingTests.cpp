#include <OsmAndCore/QtExtensions.h>

#include "MapViewTest.h"
#include "mapview/places/SavedPlaceSelectionTest.h"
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
    QTest::addColumn<bool>("typedHours");
    QTest::addColumn<bool>("halfHour");
    QTest::addColumn<bool>("cancelTyped");
    QTest::newRow("set-and-remove") << false << false << false << false << false;
    QTest::newRow("calendar-export") << true << false << false << false << false;
    QTest::newRow("landscape") << false << true << false << false << false;
    QTest::newRow("typed-hours") << false << false << true << false << false;
    QTest::newRow("typed-zero-half-hour") << false << false << true << true << false;
    QTest::newRow("typed-cancel") << false << false << true << false << true;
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
    QFETCH(bool, typedHours);
    QFETCH(bool, halfHour);
    QFETCH(bool, cancelTyped);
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
    if (typedHours) {
        auto *hours = item("parkingHours");
        auto *minutes = item("parkingMinutes");
        auto *save = item("saveParking");
        QVERIFY(hours && minutes && save);
        auto *up = minutes->property("up").value<QObject *>();
        auto *down = minutes->property("down").value<QObject *>();
        QVERIFY(up && down);
        auto *upItem = qvariant_cast<QQuickItem *>(up->property("indicator"));
        auto *downItem = qvariant_cast<QQuickItem *>(down->property("indicator"));
        QVERIFY(upItem && downItem);
        const auto touchItem = [&](QQuickItem *control, QObject *direction) {
            auto *scroll = item("parkingScroll");
            QVERIFY(scroll);
            auto *flick = qvariant_cast<QQuickItem *>(scroll->property("contentItem"));
            QVERIFY(flick);
            QTRY_VERIFY(!flick->property("moving").toBool());
            QPointF visibleCenter;
            QTRY_VERIFY(CheckedTouch::centerVisibleThroughClips(control, visibleCenter));
            QRectF before;
            bool stable = false;
            for (int attempt = 0; attempt < 30 && !stable; ++attempt) {
                before = control->mapRectToScene(control->boundingRect());
                QTest::qWait(100);
                stable = control->mapRectToScene(control->boundingRect()) == before;
            }
            QVERIFY(stable);
            QVERIFY(CheckedTouch::centerVisibleThroughClips(control, visibleCenter));
            QTRY_VERIFY(!direction->property("pressed").toBool());
            const auto center = visibleCenter.toPoint();
            QTest::touchEvent(window, touch).press(0, center, window);
            QTRY_VERIFY(direction->property("pressed").toBool());
            QTest::touchEvent(window, touch).release(0, center, window);
            QTRY_VERIFY(!direction->property("pressed").toBool());
        };
        const int initialMinutes = minutes->property("value").toInt();
        touchItem(upItem, up);
        if (QTest::currentTestFailed())
            return;
        QTRY_COMPARE(minutes->property("value").toInt(), initialMinutes + 5);
        touchItem(downItem, down);
        if (QTest::currentTestFailed())
            return;
        QTRY_COMPARE(minutes->property("value").toInt(), initialMinutes);
        auto *input = qvariant_cast<QQuickItem *>(hours->property("contentItem"));
        QVERIFY(input);
        input->forceActiveFocus();
        QTest::keyClick(window, Qt::Key_A, Qt::ControlModifier);
        QTest::keyClick(window, Qt::Key_Backspace);
        QCOMPARE(input->property("text").toString(), QString());
        QVERIFY(!save->isEnabled());
        QTest::keyClick(window, Qt::Key_0);
        QTRY_COMPARE(hours->property("value").toInt(), 0);
        QTRY_VERIFY(save->isEnabled());
        if (!halfHour) {
            QVERIFY(minutes->setProperty("value", 0));
            QTRY_VERIFY(!save->isEnabled());
            QTest::keyClick(window, Qt::Key_A, Qt::ControlModifier);
            QTest::keyClick(window, Qt::Key_2);
            QTRY_COMPARE(hours->property("value").toInt(), 2);
        }
        QTRY_VERIFY(save->isEnabled());
        QVERIFY(!item("exportParkingReminder")->property("checked").toBool());
        if (cancelTyped) {
            QTest::keyClick(window, Qt::Key_Escape);
            QTRY_VERIFY(!parkingDialog->property("visible").toBool());
            QVERIFY(favorites.parking().isEmpty());
            QVERIFY(!picker->property("visible").toBool());
            return;
        }
        QVERIFY(tap("saveParking"));
        QTRY_VERIFY(!favorites.parking().isEmpty());
        const auto parking = favorites.parking();
        QCOMPARE(parking.value(QStringLiteral("started")).toDateTime().secsTo(
                     parking.value(QStringLiteral("pickup")).toDateTime()), qint64((halfHour ? 30 : 120) * 60));
        auto *countdown = window->findChild<QObject *>(QStringLiteral("parkingCountdownPresenter"));
        QVERIFY(countdown);
        const QString expected = QStringLiteral("%1 min left").arg(halfHour ? 30 : 120);
        QTRY_VERIFY(countdown->property("text").toString().contains(expected));
        QVERIFY(!picker->property("visible").toBool());
        return;
    }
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
