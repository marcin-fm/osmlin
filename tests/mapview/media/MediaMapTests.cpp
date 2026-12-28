#include "mapview/media/MediaNotesTest.h"
#include "mapview/media/MediaTestSupport.h"
#include "mapview/MainWindow.h"
#include "settings/ApplicationProfiles.h"
#include "plugins/BundledPlugins.h"
#include "places/Favorites.h"
#include "map/MapView.h"
#include "location/MapLocation.h"
#include "media/MediaNotes.h"

#include <QClipboard>
#include <QDateTime>
#include <QDeadlineTimer>
#include <QFileInfo>
#include <QLineF>
#include <QPointer>
#include <QQmlApplicationEngine>
#include <QSettings>
#include <QStringList>
#include <QStyleHints>
#include <QTemporaryDir>
#include <QtTest>
#include <utility>

using namespace MapViewTestSupport;
using namespace MediaTestSupport;

namespace {
bool showsMediaPin(const QImage &image)
{
    const auto frame = image.convertToFormat(QImage::Format_RGB32);
    int pixels = 0;
    for (int y = 0; y < frame.height(); ++y) {
        const auto *line = reinterpret_cast<const QRgb *>(frame.constScanLine(y));
        for (int x = 0; x < frame.width(); ++x) {
            if (line[x] == qRgb(102, 67, 165) && ++pixels >= 20)
                return true;
        }
    }
    return false;
}
}

namespace {
void swipeToLastNote(QQuickWindow *window, QPointingDevice *touch, QQuickItem *flickable,
                     QQuickItem *lastMenu)
{
    const auto initialY = flickable->property("contentY").toReal();
    QVERIFY(lastMenu);
    QVERIFY(lastMenu->mapToItem(window->contentItem(), QPointF()).y() > window->height());
    saveScreenshot(window, QStringLiteral("phone-media-row-rename-initial.png"));
    const QPoint scrollStart(window->width() / 2, window->height() * 3 / 4);
    const QPoint scrollEnd(window->width() / 2, window->height() / 3);
    for (int attempt = 0; attempt < 12
         && lastMenu->mapToItem(window->contentItem(), QPointF()).y() >= window->height(); ++attempt) {
        const auto beforeSwipe = flickable->property("contentY").toReal();
        QTest::touchEvent(window, touch).press(0, scrollStart, window);
        for (int step = 1; step <= 5; ++step) {
            QTest::touchEvent(window, touch).move(0, scrollStart + (scrollEnd - scrollStart) * step / 5, window);
            QTest::qWait(20);
        }
        QTest::touchEvent(window, touch).release(0, scrollEnd, window);
        QTRY_VERIFY(flickable->property("contentY").toReal() > beforeSwipe);
        QTRY_VERIFY(!flickable->property("moving").toBool());
    }
    QTRY_VERIFY(flickable->property("contentY").toReal() > initialY);
    QTRY_VERIFY(lastMenu->mapToItem(window->contentItem(), QPointF()).y() < window->height());
    saveScreenshot(window, QStringLiteral("phone-media-row-rename-bottom.png"));
}

void centerNoteMenu(QQuickWindow *window, QObject *layers, QQuickItem *flickable, QQuickItem *button)
{
    const auto center = button->mapToItem(flickable,
        QPointF(button->width() / 2, button->height() / 2));
    const auto scrollEndY = flickable->property("originY").toReal()
        + qMax(0.0, flickable->property("contentHeight").toReal() - flickable->height());
    flickable->setProperty("contentY", qBound(flickable->property("originY").toReal(),
        flickable->property("contentY").toReal() + center.y() - flickable->height() / 2,
        scrollEndY));
    QTRY_VERIFY(!layers->property("busy").toBool());
    QTRY_VERIFY(!flickable->property("moving").toBool());
    QTRY_VERIFY(window->contentItem()->contains(button->mapToItem(window->contentItem(),
                    QPointF(button->width() / 2, button->height() / 2))));
}

template<typename Tap>
void openNoteMenu(const Tap &tap, QQuickItem *button, QObject *menu)
{
    QVERIFY(tap(button));
    QTRY_VERIFY(menu->property("opened").toBool());
}
}

void MediaNotesTest::showsMediaLibraryRowOnMapWithTouch()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    MediaNotes notes(directory.filePath(QStringLiteral("avnotes")), settings, profiles);
    BundledPlugins plugins(settings);
    const auto fileName = QStringLiteral("River Photo_2024-02-29_09-10-11_wAAAAAAA--_2.png");
    QImage photo(8, 8, QImage::Format_RGB32);
    photo.fill(Qt::red);
    QStringList photos{fileName, QStringLiteral("Second.png"), QStringLiteral("Temporary.png"),
                       QStringLiteral("Duplicate.png")};
    for (int i = 0; i < 12; ++i)
        photos.append(QStringLiteral("Z%1.png").arg(i, 2, 10, QLatin1Char('0')));
    for (const auto &name : std::as_const(photos)) {
        const auto path = directory.filePath(name);
        QVERIFY2(photo.save(path), qPrintable(name));
        QVERIFY2(notes.importFile(QUrl::fromLocalFile(path)), qPrintable(name));
    }
    QVERIFY(!notes.details(QStringLiteral("Second.png")).value(QStringLiteral("hasLocation")).toBool());
    const auto target = notes.details(fileName).value(QStringLiteral("location")).toPointF();
    QVERIFY(notes.details(fileName).value(QStringLiteral("hasLocation")).toBool());
    QCOMPARE(target, QPointF(0, 0));

    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                           {QStringLiteral("plugins"), QVariant::fromValue(&plugins)},
                                           {QStringLiteral("mediaNotes"), QVariant::fromValue(&notes)}});
    QVERIFY(window);
    auto *map = window->findChild<MapView *>();
    auto *action = window->findChild<QObject *>(QStringLiteral("mediaNotesAction"));
    QVERIFY(map && action);
    map->restoreMaps({testMap()}, QPointF(24.159547, 56.92607), 16);
    QTRY_VERIFY(map->mapAvailable());
    auto *stack = window->property("pageStack").value<QObject *>();
    QVERIFY(stack);
    auto *layers = stack->property("layers").value<QObject *>();
    QVERIFY(layers);
    QVERIFY(plugins.setEnabled(QStringLiteral("osmand.audionotes"), true));
    QVERIFY(QMetaObject::invokeMethod(action, "trigger"));
    QTRY_VERIFY(!layers->property("busy").toBool());
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    const auto menuName = QStringLiteral("mediaNoteMenu-") + fileName;
    const auto rowMenuButton = [&] { return sceneItem(window->contentItem(), menuName); };
    auto *touch = QTest::createTouchDevice();
    const auto tap = [touch](QQuickItem *control) {
        if (!control)
            return false;
        auto *targetWindow = control->window();
        if (!targetWindow)
            return false;
        const auto point = sceneCenter(control);
        QTest::touchEvent(targetWindow, touch).press(0, point, targetWindow);
        QTest::touchEvent(targetWindow, touch).release(0, point, targetWindow);
        return true;
    };
    auto *page = window->findChild<QObject *>(QStringLiteral("mediaNotesPage"));
    QVERIFY(page);
    QPointer<QObject> pageGuard(page);
    auto *menu = page->findChild<QObject *>(QStringLiteral("mediaLibraryItemMenu"));
    QVERIFY(menu);
    QSignalSpy requests(page, SIGNAL(mapRequested(QPointF)));
    QVERIFY(requests.isValid());
    auto *flickable = page->property("flickable").value<QQuickItem *>();
    QVERIFY(flickable);
    auto *lastMenu = sceneItem(window->contentItem(), QStringLiteral("mediaNoteMenu-Z11.png"));
    swipeToLastNote(window, touch, flickable, lastMenu);
    if (QTest::currentTestFailed())
        return;
    openNoteMenu(tap, lastMenu, menu);
    if (QTest::currentTestFailed())
        return;
    saveScreenshot(window, QStringLiteral("phone-media-row-rename-last-menu.png"));
    QTest::keyClick(window, Qt::Key_Escape);
    QTRY_VERIFY(!menu->property("opened").toBool());
    QTRY_VERIFY(!menu->property("visible").toBool());
    if (auto *selectMediaNotes = item("selectMediaNotes"))
        revealControl(selectMediaNotes);
    QTRY_VERIFY(!layers->property("busy").toBool());
    QTRY_VERIFY(!flickable->property("moving").toBool());
    QTRY_VERIFY(item("selectMediaNotes") && item("selectMediaNotes")->isVisible());
    QVERIFY(tap(item("selectMediaNotes")));
    QTRY_VERIFY(!rowMenuButton() || !rowMenuButton()->isVisible());
    QVERIFY(tap(item("selectMediaNotes")));
    QTRY_VERIFY(rowMenuButton() && rowMenuButton()->isVisible());
    auto *temporaryMenu = sceneItem(window->contentItem(), QStringLiteral("mediaNoteMenu-Temporary.png"));
    QVERIFY(temporaryMenu);
    centerNoteMenu(window, layers, flickable, temporaryMenu);
    if (QTest::currentTestFailed())
        return;
    saveScreenshot(window, QStringLiteral("phone-media-row-rename-temporary.png"));
    openNoteMenu(tap, temporaryMenu, menu);
    if (QTest::currentTestFailed())
        return;
    const auto menuItem = [menu](const QString &name) {
        auto *content = menu->property("contentItem").value<QQuickItem *>();
        return content ? sceneItem(content, name) : nullptr;
    };
    const auto renameAction = QStringLiteral("mediaLibraryRename");
    auto *temporaryRename = menuItem(renameAction);
    QVERIFY(temporaryRename && temporaryRename->isVisible());
    QVERIFY(tap(temporaryRename));
    auto *renameDialog = page->findChild<QObject *>(QStringLiteral("mediaRenameDialog"));
    QVERIFY(renameDialog);
    QTRY_VERIFY(renameDialog->property("opened").toBool());
    QVERIFY(notes.removeNote(QStringLiteral("Temporary.png")));
    QTRY_VERIFY(item("mediaNoteDescription") && item("mediaNoteDescription")->isVisible());
    QVERIFY(item("mediaNoteDescription")->setProperty("text", QStringLiteral("Wrong target")));
    QVERIFY(tap(item("confirmMediaNoteRename")));
    QTRY_VERIFY(!renameDialog->property("opened").toBool());
    QTRY_VERIFY(!renameDialog->property("visible").toBool());
    QVERIFY(!QFileInfo::exists(directory.filePath(QStringLiteral("avnotes/Wrong target.png"))));
    QVERIFY(QFileInfo::exists(directory.filePath(QStringLiteral("avnotes/Second.png"))));
    QVERIFY(QFileInfo::exists(directory.filePath(QStringLiteral("avnotes/") + fileName)));
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("mediaNoteMenu-Second.png"))
                && sceneItem(window->contentItem(), QStringLiteral("mediaNoteMenu-Second.png"))->isVisible());
    auto *secondMenu = sceneItem(window->contentItem(), QStringLiteral("mediaNoteMenu-Second.png"));
    if (secondMenu)
        revealControl(secondMenu);
    QTRY_VERIFY(!layers->property("busy").toBool());
    openNoteMenu(tap, secondMenu, menu);
    if (QTest::currentTestFailed())
        return;
    auto *renameItem = menuItem(renameAction);
    auto *locationItem = menuItem(QStringLiteral("mediaLibraryShowOnMap"));
    QVERIFY(renameItem && renameItem->isVisible());
    QVERIFY(locationItem && !locationItem->isVisible());
    saveScreenshot(window, QStringLiteral("phone-media-row-rename-menu.png"));
    QVERIFY(menu->setProperty("targetId", QStringLiteral("missing.png")));
    QVERIFY(tap(renameItem));
    QTRY_VERIFY(!menu->property("opened").toBool());
    QTRY_VERIFY(!menu->property("visible").toBool());
    QVERIFY(!renameDialog->property("opened").toBool());
    openNoteMenu(tap, secondMenu, menu);
    if (QTest::currentTestFailed())
        return;
    QVERIFY(tap(menuItem(renameAction)));
    QTRY_VERIFY(renameDialog->property("opened").toBool());
    QTRY_VERIFY(item("mediaNoteDescription") && item("mediaNoteDescription")->isVisible());
    saveScreenshot(window, QStringLiteral("phone-media-row-rename-dialog.png"));
    QVERIFY(tap(item("cancelMediaNoteRename")));
    QTRY_VERIFY(!renameDialog->property("opened").toBool());
    QTRY_VERIFY(!renameDialog->property("visible").toBool());
    QVERIFY(QFileInfo::exists(directory.filePath(QStringLiteral("avnotes/Second.png"))));
    secondMenu = sceneItem(window->contentItem(), QStringLiteral("mediaNoteMenu-Second.png"));
    QVERIFY(secondMenu);
    openNoteMenu(tap, secondMenu, menu);
    if (QTest::currentTestFailed())
        return;
    QVERIFY(tap(menuItem(renameAction)));
    QTRY_VERIFY(renameDialog->property("opened").toBool());
    QVERIFY(item("mediaNoteDescription")->setProperty("text", QStringLiteral("../invalid")));
    QVERIFY(tap(item("confirmMediaNoteRename")));
    QTRY_VERIFY(!notes.error().isEmpty());
    QVERIFY(renameDialog->property("opened").toBool());
    QVERIFY(QFileInfo::exists(directory.filePath(QStringLiteral("avnotes/Second.png"))));
    QVERIFY(item("mediaNoteDescription")->setProperty("text", QStringLiteral("Duplicate")));
    QVERIFY(tap(item("confirmMediaNoteRename")));
    QVERIFY(renameDialog->property("opened").toBool());
    QVERIFY(!notes.error().isEmpty());
    QVERIFY(QFileInfo::exists(directory.filePath(QStringLiteral("avnotes/Second.png"))));
    QVERIFY(QFileInfo::exists(directory.filePath(QStringLiteral("avnotes/Duplicate.png"))));
    QVERIFY(item("mediaNoteDescription")->setProperty("text", QStringLiteral("Renamed")));
    QVERIFY(tap(item("confirmMediaNoteRename")));
    QTRY_VERIFY(!renameDialog->property("opened").toBool());
    QTRY_VERIFY(!renameDialog->property("visible").toBool());
    QTRY_VERIFY(QFileInfo::exists(directory.filePath(QStringLiteral("avnotes/Renamed.png"))));
    QVERIFY(!QFileInfo::exists(directory.filePath(QStringLiteral("avnotes/Second.png"))));
    MediaNotes reopened(directory.filePath(QStringLiteral("avnotes")), settings, profiles);
    QVERIFY(!reopened.details(QStringLiteral("Renamed.png")).isEmpty());
    QVERIFY(!reopened.details(QStringLiteral("Renamed.png")).value(QStringLiteral("hasLocation")).toBool());
    QVERIFY(rowMenuButton());
    revealControl(rowMenuButton());
    QTRY_VERIFY(!layers->property("busy").toBool());
    QTRY_VERIFY(!flickable->property("moving").toBool());
    QTRY_VERIFY(rowMenuButton() && window->contentItem()->contains(rowMenuButton()->mapToItem(window->contentItem(),
                     QPointF(rowMenuButton()->width() / 2, rowMenuButton()->height() / 2))));
    QVERIFY(!window->grabWindow().isNull());
    saveScreenshot(window, QStringLiteral("phone-media-row-map-before.png"));
    openNoteMenu(tap, rowMenuButton(), menu);
    if (QTest::currentTestFailed())
        return;
    auto *mapItem = menuItem(QStringLiteral("mediaLibraryShowOnMap"));
    QVERIFY(mapItem && mapItem->isVisible() && mapItem->window());
    saveScreenshot(window, QStringLiteral("phone-media-row-map-menu.png"));
    QCOMPARE(requests.size(), 0);
    const auto priorCenter = map->center();
    QVERIFY(QLineF(priorCenter, target).length() > 0.00001);
    MapLocation location;
    location.beginSimulation();
    map->setLocation(&location);
    location.recenter();
    QVERIFY(location.following());
    QVERIFY(tap(mapItem));
    QTRY_VERIFY(!location.following());
    QTRY_VERIFY_WITH_TIMEOUT(QLineF(map->center(), target).length() < 0.0001, 10000);
    QTRY_COMPARE(layers->property("depth").toInt(), 1);
    QTRY_VERIFY(pageGuard.isNull() || (qobject_cast<QQuickItem *>(pageGuard.data())
                && !qobject_cast<QQuickItem *>(pageGuard.data())->isVisible()));
    map->setLocation(nullptr);
    // The map handler clears the page stack; do not dereference page or menu here.
}

namespace {
void importRiverPhoto(MediaNotes &notes, const QString &source, QImage &photo)
{
    photo.fill(Qt::red);
    QVERIFY(photo.save(source));
    QVERIFY(notes.importFile(QUrl::fromLocalFile(source)));
}

template<typename Item, typename Reveal>
void verifyPhotoPreview(QQuickWindow *window, QPointingDevice *touch, const Item &item, const Reveal &reveal)
{
    QTRY_VERIFY(item("showMediaNoteOnMap") && item("showMediaNoteOnMap")->isVisible());
    QTRY_VERIFY(item("mediaNotePhotoPreview") && item("mediaNotePhotoPreview")->isVisible());
    const auto created = QDateTime(QDate(2026, 1, 2), QTime(3, 4, 5));
    QCOMPARE(item("mediaNoteCreated")->property("text").toString(),
             QStringLiteral("Created: %1").arg(QLocale().toString(created, QLocale::ShortFormat)));
    QVERIFY(reveal("mediaNoteCreated"));
    QGuiApplication::clipboard()->setText(QStringLiteral("creation-date-sentinel"));
    auto *createdControl = item("mediaNoteCreated");
    QVERIFY(createdControl && createdControl->isVisible());
    const auto createdPoint = sceneCenter(createdControl);
    QTest::touchEvent(window, touch).press(0, createdPoint, window);
    QTest::qWait(QGuiApplication::styleHints()->mousePressAndHoldInterval() + 200);
    QTest::touchEvent(window, touch).release(0, createdPoint, window);
    QTRY_COMPARE(QGuiApplication::clipboard()->text(), QLocale().toString(created, QLocale::ShortFormat));
    QCOMPARE(item("mediaNoteDetails")->property("text").toString(), QStringLiteral("Format: PNG"));
    QTRY_VERIFY(item("mediaNoteResolution") && item("mediaNoteResolution")->isVisible());
    QCOMPARE(item("mediaNoteResolution")->property("text").toString(), QStringLiteral("Resolution: 8 × 8"));
    saveScreenshot(window, QStringLiteral("phone-media-note.png"));
}

template<typename Item, typename Tap>
void verifyVideoPreviews(MediaNotes &notes, QObject *action, QQuickWindow *window,
                         const Item &item, const Tap &tap)
{
    const auto videoFixture = QFINDTESTDATA("../../fixtures/media-details.webm");
    const auto wideVideoFixture = QFINDTESTDATA("../../fixtures/media-details-wide.webm");
    QVERIFY(!videoFixture.isEmpty());
    QVERIFY(!wideVideoFixture.isEmpty());
    QVERIFY(notes.importFile(QUrl::fromLocalFile(videoFixture)));
    QVERIFY(notes.importFile(QUrl::fromLocalFile(wideVideoFixture)));
    notes.setSortMode(MediaNotes::SizeAscending);
    QVERIFY(QMetaObject::invokeMethod(action, "trigger"));
    QVERIFY(layersReady(window));
    auto *videoPage = item("mediaNotesPage");
    QTRY_VERIFY(videoPage && videoPage->isVisible());
    QVERIFY(videoPage->setProperty("noteId", QStringLiteral("media-details.webm")));
    QTRY_VERIFY(item("mediaNoteResolution") && item("mediaNoteResolution")->isVisible());
    QCOMPARE(item("mediaNoteResolution")->property("text").toString(), QStringLiteral("Resolution: 64 × 48"));
    QCOMPARE(item("mediaNotePlaybackTime")->property("text").toString(), QStringLiteral("0:00 / 0:02"));
    QCOMPARE(item("openMediaNote")->property("text").toString(), QStringLiteral("Play"));

    QTRY_VERIFY(item("nextMediaNote") && item("nextMediaNote")->isVisible()
                && item("nextMediaNote")->isEnabled());
    QVERIFY(tap("nextMediaNote"));
    QCOMPARE(videoPage->property("noteId").toString(), QStringLiteral("media-details-wide.webm"));
    QVERIFY(item("mediaNoteResolution")->property("detailValue").toString() != QStringLiteral("64 × 48"));
    QTRY_COMPARE(item("mediaNoteResolution")->property("text").toString(), QStringLiteral("Resolution: 96 × 64"));
    QTRY_COMPARE(item("mediaNoteDuration")->property("text").toString(), QStringLiteral("Duration: 00:03"));
    saveScreenshot(window, QStringLiteral("phone-media-second-video-resolution.png"));

    QTRY_VERIFY(item("previousMediaNote") && item("previousMediaNote")->isVisible()
                && item("previousMediaNote")->isEnabled());
    QVERIFY(tap("previousMediaNote"));
    QCOMPARE(videoPage->property("noteId").toString(), QStringLiteral("media-details.webm"));
    QVERIFY(item("mediaNoteResolution")->property("detailValue").toString() != QStringLiteral("96 × 64"));
    QTRY_COMPARE(item("mediaNoteResolution")->property("text").toString(), QStringLiteral("Resolution: 64 × 48"));
    QTRY_COMPARE(item("mediaNoteDuration")->property("text").toString(), QStringLiteral("Duration: 00:02"));
}
}

void MediaNotesTest::opensMediaNotePinWithTouch()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    MediaNotes notes(directory.filePath(QStringLiteral("avnotes")), settings, profiles);
    Favorites favorites(directory.filePath(QStringLiteral("favorites.gpx")));
    notes.setFavorites(&favorites);
    MapLocation location;
    BundledPlugins plugins(settings);
    const auto id = QStringLiteral("osmand.audionotes");
    const auto fileName = QStringLiteral("River Photo_2026-01-02_03-04-05_0wJdvAa0--.png");
    const auto source = directory.filePath(fileName);
    QImage photo(8, 8, QImage::Format_RGB32);
    importRiverPhoto(notes, source, photo);
    if (QTest::currentTestFailed())
        return;

    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                            {QStringLiteral("plugins"), QVariant::fromValue(&plugins)},
                                            {QStringLiteral("favorites"), QVariant::fromValue(&favorites)},
                                            {QStringLiteral("location"), QVariant::fromValue(&location)},
                                            {QStringLiteral("mediaNotes"), QVariant::fromValue(&notes)}});
    QVERIFY(window);
    auto *map = window->findChild<MapView *>();
    auto *action = window->findChild<QObject *>(QStringLiteral("mediaNotesAction"));
    QVERIFY(map && action);
    map->restoreMaps({testMap()}, QPointF(24.159547, 56.92607), 16);
    QTRY_VERIFY(map->mapAvailable());
    QTRY_COMPARE(map->zoom(), 16);
    QVERIFY(!action->property("visible").toBool());
    QVERIFY(plugins.setEnabled(id, true));
    QTRY_VERIFY(action->property("visible").toBool());
    notes.setSortMode(MediaNotes::Nearest);
    QVERIFY(QMetaObject::invokeMethod(action, "trigger"));
    QVERIFY(layersReady(window));
    auto *libraryPage = window->findChild<QObject *>(QStringLiteral("mediaNotesPage"));
    QVERIFY(libraryPage);
    QVERIFY(!location.coordinate().isValid());
    QTRY_COMPARE(libraryPage->property("sortReference").toPointF(), map->center());
    location.beginSimulation();
    const QGeoCoordinate fix(56.927, 24.16);
    location.setSimulatedFix(QGeoPositionInfo(fix, QDateTime::currentDateTimeUtc()));
    QTRY_COMPARE(libraryPage->property("sortReference").toPointF(), QPointF(fix.longitude(), fix.latitude()));

    const auto item = [window](const char *name) { return mediaItem(window, name); };
    auto *touch = QTest::createTouchDevice();
    const auto tap = [&](const char *name) { return tapMediaControl(window, touch, item(name)); };
    const auto reveal = [&](const char *name) {
        auto *control = item(name);
        if (!control || !control->isVisible())
            return false;
        revealControl(control);
        return true;
    };
    QTRY_VERIFY(item("showMediaNotes") && item("showMediaNotes")->isVisible());
    QTRY_VERIFY(item("mediaNoteDescription-0") && item("mediaNoteDescription-0")->isVisible());
    QTRY_VERIFY(item("mediaNoteDescription-0")->property("text").toString().contains(QStringLiteral(" | ")));
    saveScreenshot(window, QStringLiteral("phone-media-list-distance.png"));
    QTRY_VERIFY(item("groupMediaNotes") && item("groupMediaNotes")->isVisible());
    QVERIFY(tap("groupMediaNotes"));
    QTRY_VERIFY(notes.grouped());
    QTRY_VERIFY(item("mediaGroup-Photo") && item("mediaNote-0"));
    QVERIFY(tap("mediaGroup-Photo"));
    QTRY_VERIFY(!item("mediaNote-0"));
    QVERIFY(tap("mediaGroup-Photo"));
    QTRY_VERIFY(item("mediaNote-0") && item("mediaNote-0")->isVisible());
    QVERIFY(tap("groupMediaNotes"));
    QTRY_VERIFY(!notes.grouped());
    QVERIFY(tap("selectMediaNotes"));
    QTRY_VERIFY(item("selectAllMediaNotes") && item("selectAllMediaNotes")->isVisible());
    auto *selectionActions = item("mediaSelectionActions");
    QVERIFY(selectionActions);
    QVERIFY(QMetaObject::invokeMethod(selectionActions, "forceLayout"));
    QSignalSpy selectAllClicked(item("selectAllMediaNotes"), SIGNAL(clicked()));
    saveScreenshot(window, QStringLiteral("phone-media-select-before.png"));
    QVERIFY(tap("selectAllMediaNotes"));
    saveScreenshot(window, QStringLiteral("phone-media-select-after.png"));
    QTRY_COMPARE(selectAllClicked.size(), 1);
    QTRY_VERIFY(item("deleteMediaSelection") && item("deleteMediaSelection")->isEnabled());
    QTRY_COMPARE(item("selectAllMediaNotes")->property("text").toString(), QStringLiteral("Deselect all"));
    QVERIFY(tap("selectAllMediaNotes"));
    QTRY_VERIFY(!item("deleteMediaSelection")->isEnabled());
    QTRY_COMPARE(item("selectAllMediaNotes")->property("text").toString(), QStringLiteral("Select all"));
    QVERIFY(tap("selectAllMediaNotes"));
    QTRY_VERIFY(item("deleteMediaSelection")->isEnabled());
    QVERIFY(tap("deleteMediaSelection"));
    QTRY_VERIFY(item("confirmDeleteMediaSelection") && item("confirmDeleteMediaSelection")->isVisible());
    QTest::keyClick(window, Qt::Key_Escape);
    QTRY_VERIFY(!item("confirmDeleteMediaSelection") || !item("confirmDeleteMediaSelection")->isVisible());
    QCOMPARE(notes.notes().size(), 1);
    QVERIFY(tap("selectMediaNotes"));
    QVERIFY(tap("showMediaNotes"));
    QTRY_VERIFY(!notes.showOnMap());
    QVERIFY(tap("showMediaNotes"));
    QTRY_VERIFY(notes.showOnMap());
    QTRY_VERIFY(item("mediaNote-0"));
    QVERIFY(tap("mediaNote-0"));
    verifyPhotoPreview(window, touch, item, reveal);
    if (QTest::currentTestFailed())
        return;
    QTRY_VERIFY(item("mediaNoteLocation") && item("mediaNoteLocation")->isVisible());
    QVERIFY(reveal("mediaNoteLocation"));
    QVERIFY(!window->grabWindow().isNull());
    QVERIFY(tap("mediaNoteLocation"));
    QVERIFY(layersReady(window));
    map->clearSelectedPlace();
    QCOMPARE(notes.pins().size(), 1);
    QCOMPARE(notes.pins().first().id, fileName);
    const auto pinLocation = notes.pins().first().location;
    QVERIFY(QLineF(pinLocation, QPointF(24.159547, 56.92607)).length() < 0.001);
    QTRY_VERIFY_WITH_TIMEOUT(QLineF(map->center(), pinLocation).length() < 0.0001, 10000);
    // Allow symbol updates between fresh captures; detail and pin must be in the same frame.
    const auto waitForPin = [window, map](bool visible, int consecutive) {
        const QDeadlineTimer deadline(10000);
        int matching = 0;
        while (!deadline.hasExpired()) {
            QTest::qWait(100);
            const auto frame = mapImage(window);
            // mapImage keeps the window center. Look near the tap target when
            // visible, but reject a lingering pin anywhere in the crop when hidden.
            const auto center = frame.rect().center()
                + (sceneCenter(map) - window->contentItem()->boundingRect().center().toPoint()) * frame.devicePixelRatio();
            const int radius = qCeil(24 * frame.devicePixelRatio());
            const QRect target(center - QPoint(radius, radius), center + QPoint(radius, radius));
            if (hasMapDetail(frame) && frame.rect().contains(target)
                && showsMediaPin(visible ? frame.copy(target) : frame) == visible) {
                if (++matching >= consecutive)
                    return true;
            } else {
                matching = 0;
            }
        }
        return false;
    };
    const bool pinVisible = waitForPin(true, 1);
    if (!pinVisible)
        saveScreenshot(window, QStringLiteral("phone-media-note-pin-missing.png"));
    QVERIFY(pinVisible);
    QTRY_VERIFY_WITH_TIMEOUT(hasMapDetail(mapImage(window)), 10000);
    saveScreenshot(window, QStringLiteral("phone-media-note-pin.png"));
    notes.setShowOnMap(false);
    QVERIFY(!notes.showOnMap());
    QVERIFY(notes.pins().isEmpty());
    QVERIFY(waitForPin(false, 2));
    notes.setShowOnMap(true);
    QVERIFY(notes.showOnMap());
    QCOMPARE(notes.pins().size(), 1);
    QCOMPARE(notes.pins().first().id, fileName);
    QCOMPARE(notes.pins().first().location, pinLocation);
    QVERIFY(waitForPin(true, 1));
    QSignalSpy selection(map, &MapView::mediaNoteSelected);
    QVERIFY(tapMediaControl(window, touch, map));
    QTRY_COMPARE(selection.size(), 1);
    QTRY_VERIFY(item("openMediaNote") && item("openMediaNote")->isVisible());
    QCOMPARE(selection.first().at(0).toString(), fileName);
    QTRY_VERIFY(item("saveMediaNoteCopy") && item("saveMediaNoteCopy")->isVisible());

    QVERIFY(layersReady(window));
    const QPointF favoriteLocation(24.162, 56.925);
    QVERIFY(favorites.add(QStringLiteral("River crossing"), QStringLiteral("Trip"), favoriteLocation));
    QVERIFY(notes.attachToFavorite(fileName, 0, favorites.favoriteDetails(0)));
    QTRY_VERIFY(item("renameMediaNote") && item("renameMediaNote")->isVisible());
    QVERIFY(tapMediaItem(window, touch, "renameMediaNote"));
    QTRY_VERIFY(item("mediaNoteDescription") && item("mediaNoteDescription")->isVisible());
    QTRY_VERIFY(item("mediaNoteDescription")->hasActiveFocus());
    for (const char key : QByteArray("river bank"))
        QTest::keyClick(window, key);
    QTRY_COMPARE(item("mediaNoteDescription")->property("text").toString(), QStringLiteral("river bank"));
    QVERIFY(tap("confirmMediaNoteRename"));
    const auto renamed = QStringLiteral("river bank Photo_2026-01-02_03-04-05_0wJdvAa0--.png");
    QTRY_VERIFY(!notes.details(renamed).isEmpty());
    QCOMPARE(notes.pins().first().id, renamed);
    QVERIFY(notes.attachedFavorites(fileName).isEmpty());
    const auto attachedToBridge = notes.attachedFavorites(renamed);
    QCOMPARE(attachedToBridge.size(), 1);
    QVERIFY(tapMediaItem(window, touch, "deleteMediaNote"));
    QTRY_VERIFY(item("confirmMediaNoteDelete") && item("confirmMediaNoteDelete")->isVisible());
    saveScreenshot(window, QStringLiteral("phone-delete-media-note.png"));
    QTest::keyClick(window, Qt::Key_Escape);
    QTRY_VERIFY(!item("confirmMediaNoteDelete") || !item("confirmMediaNoteDelete")->isVisible());
    QCOMPARE(notes.notes().size(), 1);
    QCOMPARE(notes.attachedFavorites(renamed).size(), 1);
    QVERIFY(tap("deleteMediaNote"));
    QTRY_VERIFY(item("confirmMediaNoteDelete") && item("confirmMediaNoteDelete")->isVisible());
    QVERIFY(tap("confirmMediaNoteDelete"));
    QTRY_VERIFY(notes.notes().isEmpty());
    QVERIFY(notes.attachedFavorites(renamed).isEmpty());
    QTRY_VERIFY(item("showMediaNotes")->isVisible());

    const auto secondName = QStringLiteral("Second.png");
    const auto secondPhoto = directory.filePath(secondName);
    QVERIFY(photo.save(secondPhoto));
    QVERIFY(notes.importFile(QUrl::fromLocalFile(source)));
    QVERIFY(notes.importFile(QUrl::fromLocalFile(secondPhoto)));
    QTRY_VERIFY(item("mediaLibrarySummary"));
    QTRY_VERIFY(item("mediaLibrarySummary")->property("text").toString().contains(QStringLiteral("Photos: 2")));
    const auto librarySize = QFileInfo(source).size() + QFileInfo(secondPhoto).size();
    QCOMPARE(item("mediaLibrarySummary")->property("text").toString().section(u'\n', 1),
             QStringLiteral("Total size: %1").arg(QLocale().formattedDataSize(librarySize)));
    QTRY_VERIFY(item("mediaNotesGridView") && item("mediaNotesGridView")->isVisible());
    window->grabWindow();
    QVERIFY(tap("mediaNotesGridView"));
    QTRY_VERIFY(notes.gridView());
    MediaNotes reopened(directory.filePath(QStringLiteral("avnotes")), settings, profiles);
    QVERIFY(reopened.gridView());
    QTRY_VERIFY(item("mediaNote-0") && item("mediaNote-1"));
    QTRY_COMPARE(sceneCenter(item("mediaNote-0")).y(), sceneCenter(item("mediaNote-1")).y());
    saveScreenshot(window, QStringLiteral("phone-media-grid.png"));
    QTRY_VERIFY(item("mediaNote-0") && item("mediaNote-0")->isVisible());
    window->grabWindow();
    QVERIFY(tap("mediaNote-0"));
    auto *page = item("mediaNotesPage");
    QVERIFY(page);
    QTRY_COMPARE(page->property("noteId").toString(), fileName);
    QTRY_VERIFY(item("nextMediaNote") && item("nextMediaNote")->isEnabled());
    window->grabWindow();
    QVERIFY(tap("nextMediaNote"));
    QTRY_COMPARE(page->property("noteId").toString(), secondName);
    QVERIFY(!item("nextMediaNote")->isEnabled());
    QVERIFY(tap("previousMediaNote"));
    QTRY_COMPARE(page->property("noteId").toString(), fileName);
    QVERIFY(!item("previousMediaNote")->isEnabled());
    saveScreenshot(window, QStringLiteral("phone-media-gallery.png"));

    QVERIFY(notes.attachToFavorite(fileName, 0, favorites.favoriteDetails(0)));
    QTRY_VERIFY(item("mediaAttachedFavorite") && item("mediaAttachedFavorite")->isVisible());
    QCOMPARE(item("mediaAttachedFavorite")->property("text").toString(), QStringLiteral("River crossing · Trip"));
    QVERIFY(reveal("detachMediaFavorite"));
    QVERIFY(!window->grabWindow().isNull());
    QVERIFY(tap("detachMediaFavorite"));
    QTRY_VERIFY(item("confirmDetachMediaFavorite") && item("confirmDetachMediaFavorite")->isVisible());
    QTest::keyClick(window, Qt::Key_Escape);
    QTRY_VERIFY(!item("confirmDetachMediaFavorite") || !item("confirmDetachMediaFavorite")->isVisible());
    QCOMPARE(notes.attachedFavorites(fileName).size(), 1);
    QVERIFY(tapMediaItem(window, touch, "detachMediaFavorite"));
    QTRY_VERIFY(item("confirmDetachMediaFavorite") && item("confirmDetachMediaFavorite")->isVisible());
    QVERIFY(!window->grabWindow().isNull());
    QVERIFY(tap("confirmDetachMediaFavorite"));
    QTRY_VERIFY(notes.attachedFavorites(fileName).isEmpty());
    QVERIFY(QFileInfo::exists(notes.localUrl(fileName).toLocalFile()));
    QVERIFY(notes.attachToFavorite(fileName, 0, favorites.favoriteDetails(0)));
    QTRY_VERIFY(item("mediaAttachedFavorite") && item("mediaAttachedFavorite")->isVisible());
    auto *favoriteControl = item("mediaAttachedFavorite");
    auto visibleRect = [&] {
        QRectF bounds(QPointF(0, 0), QSizeF(window->size()));
        for (auto *parent = favoriteControl->parentItem(); parent; parent = parent->parentItem()) {
            if (parent->clip())
                bounds = bounds.intersected(parent->mapRectToScene(parent->boundingRect()));
        }
        return bounds;
    };
    auto controlRect = [&] { return favoriteControl->mapRectToScene(favoriteControl->boundingRect()); };
    for (int attempt = 0; attempt < 4 && !visibleRect().contains(controlRect()); ++attempt) {
        const auto clip = visibleRect();
        const QPoint start(qRound(clip.center().x()), qRound(clip.top() + clip.height() * 0.75));
        const QPoint end(qRound(clip.center().x()), qRound(clip.top() + clip.height() * 0.30));
        QTest::touchEvent(window, touch).press(0, start, window);
        for (int step = 1; step <= 8; ++step) {
            QTest::qWait(25);
            QTest::touchEvent(window, touch).move(0, start + (end - start) * step / 8, window);
        }
        QTest::touchEvent(window, touch).release(0, end, window);
        QTest::qWait(500);
    }
    QTRY_VERIFY(favoriteControl->isVisible() && favoriteControl->isEnabled()
                && visibleRect().contains(controlRect()));
    QVERIFY(!window->grabWindow().isNull());
    saveScreenshot(window, QStringLiteral("phone-media-favorite-before-map.png"));
    QVERIFY(tapMediaControl(window, touch, favoriteControl));
    QTRY_VERIFY(QLineF(map->center(), favoriteLocation).length() < 0.00005);

    verifyVideoPreviews(notes, action, window, item, tap);
    if (QTest::currentTestFailed())
        return;
    QVERIFY(plugins.setEnabled(id, false));
    QCOMPARE(map->mediaNotes(), nullptr);
    QVERIFY(notes.showOnMap());
}
