#include <OsmAndCore/QtExtensions.h>
#include <OsmAndCore/GpxDocument.h>

#include "MapViewTest.h"
#include "mapview/CheckedTouch.h"
#include "mapview/TestSupport.h"
#include "fixtures/WaypointGroup.h"
#include "map/MapView.h"
#include "tracks/TrackList.h"
#include "tracks/TrackActivity.h"
#include "tracks/Tracks.h"
#include "fixtures/MapDownloadFixtures.h"
#include "mapview/MainWindow.h"

#include <QAccessible>
#include <QDir>
#include <QFile>
#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QUrl>
#include <QtTest>
#include <algorithm>

using namespace MapViewTestSupport;

void MapViewTest::selectedTrackMenuLandscapeTouch()
{
    using namespace MapDownloadFixtures;
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    Tracks tracks(directory.filePath("tracks"));
    QVERIFY(tracks.createFolder({}, "Trips"));
    const auto source = directory.filePath("River.gpx");
    QVERIFY(writeFile(source, waypointGroupGpx));
    QVERIFY(tracks.importGpx(QUrl::fromLocalFile(source)));
    QVERIFY(tracks.importGpx(QUrl::fromLocalFile(source), "Trips"));
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{"width", 640}, {"height", 280},
                                          {"tracks", QVariant::fromValue(&tracks)}},
                                  MainWindowReady::ActiveMaximized);
    QVERIFY(window);
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    const auto trigger = [window](const char *name) {
        auto *action = window->findChild<QObject *>(QString::fromLatin1(name));
        return action && QMetaObject::invokeMethod(action, "trigger");
    };
    auto *touch = QTest::createTouchDevice();
    const auto tap = [window, touch](const QPoint &point) {
        QTest::touchEvent(window, touch).press(0, point, window);
        QTest::touchEvent(window, touch).release(0, point, window);
    };
    QVERIFY(trigger("tracksAction"));
    waitForLayers(window);
    QVERIFY(trigger("selectTracksAction"));
    QTRY_VERIFY(item("selectAllTracks") && item("selectAllTracks")->isVisible());
    window->grabWindow();
    tap(sceneCenter(item("selectAllTracks")));
    QTRY_COMPARE(item("tracksPage")->property("selectionCount").toInt(), 2);
    QTRY_VERIFY(item("selectedTracksOptions") && item("selectedTracksOptions")->isVisible());
    tap(sceneCenter(item("selectedTracksOptions")));
    QTRY_VERIFY(item("selectedTracksMenuScroll") && item("selectedTracksMenuScroll")->isVisible());
    window->resize(640, 244);
    QTRY_COMPARE(window->height(), 244);
    auto *menu = window->findChild<QObject *>(QStringLiteral("selectedTracksMenu"));
    QVERIFY(menu);
    auto *menuItem = item("selectedTracksMenuScroll");
    const auto cancelPoint = menuItem->mapToScene({menuItem->width() - 40, menuItem->height() + 24}).toPoint();
    tap(cancelPoint);
    QTRY_VERIFY(!menu->property("visible").toBool());
    QCOMPARE(item("tracksPage")->property("selectionCount").toInt(), 2);
    tap(sceneCenter(item("selectedTracksOptions")));
    QTRY_VERIFY(menu->property("visible").toBool());
    auto *scroll = item("selectedTracksMenuScroll");
    auto *last = item("deleteSelectedTracks");
    QVERIFY(last);
    const auto isWithinScroll = [scroll](QQuickItem *row) {
        const auto top = row->mapToItem(scroll, {0, 0}).y();
        return top >= -1 && top + row->height() <= scroll->height() + 1;
    };
    QTRY_VERIFY(isWithinScroll(item("exportSelectedTracks")));
    QTRY_VERIFY(isWithinScroll(item("moveSelectedTracks")));
    saveScreenshot(window, QStringLiteral("selected-tracks-menu-top.png"));
    const auto start = scroll->mapToScene({scroll->width() * 0.6, scroll->height() * 0.8}).toPoint();
    const auto end = scroll->mapToScene({scroll->width() * 0.6, scroll->height() * 0.2}).toPoint();
    for (int attempt = 0; attempt < 6 && !isWithinScroll(last); ++attempt) {
        QTest::touchEvent(window, touch).press(0, start, window);
        for (int step = 1; step <= 6; ++step) {
            QTest::qWait(16);
            QTest::touchEvent(window, touch).move(0, start + (end - start) * step / 6, window);
        }
        QTest::touchEvent(window, touch).release(0, end, window);
        QTest::qWait(400);
    }
    QTRY_VERIFY(isWithinScroll(last));
    QVERIFY(isWithinScroll(item("setSelectedTrackActivity")));
    QTest::qWait(1500);
    saveScreenshot(window, QStringLiteral("selected-tracks-menu-bottom.png"));
    QSignalSpy activityRequested(menu, SIGNAL(activityRequested()));
    tap(sceneCenter(item("setSelectedTrackActivity")));
    saveScreenshot(window, QStringLiteral("selected-tracks-activity-tapped.png"));
    QTRY_COMPARE(activityRequested.size(), 1);
    const auto activityDialogVisible = [window] {
        const auto dialogs = window->findChildren<QObject *>(QStringLiteral("trackActivityDialog"));
        return std::any_of(dialogs.cbegin(), dialogs.cend(), [](QObject *dialog) {
            return dialog->property("visible").toBool();
        });
    };
    QTRY_VERIFY(activityDialogVisible());
    QCOMPARE(tracks.rowCount(), 2);
}

static void rejectMalformedActivity(Tracks &reopened, const QString &library)
{
    const auto hill = QDir(library).filePath("Hill.gpx");
    const auto broken = QByteArrayLiteral("<gpx><metadata><extensions><activity>broken");
    QVERIFY(MapDownloadFixtures::writeFile(hill, broken));
    QVERIFY(!reopened.setActivity("Hill.gpx", "car"));
    QCOMPARE(reopened.activity(reopened.rowForFile("Hill.gpx")), QStringLiteral("hiking"));
    QFile brokenFile(hill);
    QVERIFY(brokenFile.open(QIODevice::ReadOnly));
    QCOMPARE(brokenFile.readAll(), broken);
}

static void editLateMetadata(const QTemporaryDir &directory)
{
    // Android also reads metadata after other root children. Updating it must
    // not insert a second metadata element or disturb unrelated extensions.
    const auto late = directory.filePath("late.gpx");
    QVERIFY(MapDownloadFixtures::writeFile(late, R"(<gpx xmlns="http://www.topografix.com/GPX/1/1" xmlns:x="urn:custom" xmlns:o="https://osmand.net"><wpt lat="1" lon="2"/><metadata><extensions><x:activity>keep</x:activity><o:activity>hiking</o:activity></extensions></metadata><extensions><x:data>root</x:data></extensions></gpx>)"));
    QCOMPARE(TrackActivity::read(late), QStringLiteral("hiking"));
    QVERIFY(TrackActivity::write(late, QStringLiteral("car")));
    QCOMPARE(TrackActivity::read(late), QStringLiteral("car"));
    QFile lateFile(late);
    QVERIFY(lateFile.open(QIODevice::ReadOnly));
    const auto lateContents = lateFile.readAll();
    QCOMPARE(lateContents.count("<metadata>"), 1);
    QVERIFY(lateContents.contains("<x:activity>keep</x:activity>"));
    QVERIFY(lateContents.contains("<x:data>root</x:data>"));
    lateFile.close();
    QVERIFY(TrackActivity::write(late, {}));
    QVERIFY(TrackActivity::read(late).isEmpty());
}

void MapViewTest::editsTrackActivityWithoutChangingOtherGpxData()
{
    using namespace MapDownloadFixtures;
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto source = directory.filePath("River.gpx");
    const auto library = directory.filePath("tracks");
    const QByteArray gpx = R"(<gpx version="1.1" xmlns="http://www.topografix.com/GPX/1/1"
        xmlns:old="https://osmand.net" xmlns:custom="urn:custom">
        <metadata><name>River</name><extensions>
            <old:activity>hiking</old:activity><custom:activity>untouched</custom:activity>
            <custom:data custom:kind="custom:example"><![CDATA[A < B]]></custom:data>
        </extensions></metadata>
        <trk><trkseg><trkpt lat="56" lon="24"/><trkpt lat="56.01" lon="24"/>
        <extensions><old:activity>keep-segment-extension</old:activity></extensions>
        </trkseg></trk></gpx>)";
    QVERIFY(writeFile(source, gpx));
    Tracks tracks(library);
    QVERIFY(tracks.importGpx(QUrl::fromLocalFile(source)));
    QCOMPARE(tracks.activity(0), QStringLiteral("hiking"));
    QVERIFY(tracks.setShown(0, false));
    QVERIFY(tracks.setAppearance(0, "#80665544", "12"));
    QVERIFY(!tracks.setActivity("River.gpx", "unknown"));
    QCOMPARE(tracks.activity(0), QStringLiteral("hiking"));
    QSignalSpy changed(&tracks, &Tracks::dataChanged);
    QVERIFY2(tracks.setActivity("River.gpx", "car"), qPrintable(tracks.error()));
    QCOMPARE(changed.size(), 1);
    QCOMPARE(tracks.overview(0).value("activity").toString(), QStringLiteral("Car"));
    const auto managed = QDir(library).filePath("River.gpx");
    QFile input(managed);
    QVERIFY(input.open(QIODevice::ReadOnly));
    const auto contents = input.readAll();
    input.close();
    QVERIFY(contents.contains("xmlns:custom=\"urn:custom\""));
    QVERIFY(contents.contains("<custom:activity>untouched</custom:activity>"));
    QVERIFY(contents.contains("custom:kind=\"custom:example\""));
    QVERIFY(contents.contains("<![CDATA[A < B]]>"));
    QVERIFY(contents.contains("<old:activity>keep-segment-extension</old:activity>"));
    QVERIFY(contents.contains("https://osmand.net/docs/technical/osmand-file-formats/osmand-gpx"));
    QVERIFY(!contents.contains(">hiking<"));
    Tracks reopened(library);
    QCOMPARE(reopened.activity(0), QStringLiteral("car"));
    QCOMPARE(reopened.overview(0).value("distance"), tracks.overview(0).value("distance"));
    QCOMPARE(reopened.appearance(0), tracks.appearance(0));
    QVERIFY(!reopened.isShown(0));
    QVERIFY(reopened.setActivity("River.gpx", {}));
    QVERIFY(Tracks(library).activity(0).isEmpty());

    const auto second = directory.filePath("Hill.gpx");
    QVERIFY(writeFile(second, R"(<gpx><wpt lat="56" lon="24"><name>Hill</name></wpt></gpx>)"));
    QVERIFY(reopened.importGpx(QUrl::fromLocalFile(second)));
    QVERIFY(reopened.setActivity("Hill.gpx", "hiking"));
    TrackList list;
    list.setTracks(&reopened);
    list.setSearching(true);
    list.setOrganization({{"type", "ACTIVITY"}});
    QCOMPARE(list.filesInGroups({"hiking"}), QStringList{"Hill.gpx"});
    rejectMalformedActivity(reopened, library);
    if (QTest::currentTestFailed())
        return;
    editLateMetadata(directory);
}



static void checkSavedColoring(const QTemporaryDir &directory, const QString &coloring)
{
    Tracks reopened(directory.filePath("tracks"));
    for (const auto &file : {QStringLiteral("River.gpx"), QStringLiteral("Trips/River.gpx")}) {
        const auto appearance = reopened.appearance(reopened.rowForFile(file));
        QCOMPARE(appearance.value("width").toString(), QStringLiteral("7"));
        QCOMPARE(appearance.value("coloring").toString(), coloring);
        if (coloring == QStringLiteral("routeInfo_surface") || coloring == QStringLiteral("elevation"))
            QCOMPARE(appearance.value("gradientPalette").toString(), QStringLiteral("test"));
        if (coloring != QStringLiteral("elevation"))
            continue;
        QVERIFY(appearance.value("showArrows").toBool());
        QVERIFY(!appearance.value("showStartFinish").toBool());
        QCOMPARE(appearance.value("lineStyle").toString(), QStringLiteral("solid"));
        QCOMPARE(appearance.value("visualization").toString(), QStringLiteral("fixed_height"));
        QCOMPARE(appearance.value("fixedHeight").toDouble(), 1001.0);
        QCOMPARE(appearance.value("exaggeration").toDouble(), 1.1);
        QCOMPARE(appearance.value("linePosition").toString(), QStringLiteral("top"));
        QCOMPARE(appearance.value("wallColor").toString(), QStringLiteral("none"));
        const auto splitOptions = reopened.splitOptions(reopened.rowForFile(file));
        QCOMPARE(splitOptions.value("type").toString(), QStringLiteral("distance"));
        QCOMPARE(splitOptions.value("interval").toDouble(), 1001.0);
    }
}

void MapViewTest::setsIndividualAndSelectedTrackActivityWithTouch()
{
    using namespace MapDownloadFixtures;
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QVERIFY(QDir().mkpath(directory.filePath("color-palette")));
    QVERIFY(writeFile(directory.filePath("color-palette/route_elevation_test.txt"), "0,255,0,255\n1,0,0,255\n"));
    Tracks tracks(directory.filePath("tracks"));
    QVERIFY(tracks.createFolder({}, "Trips"));
    const auto source = directory.filePath("River.gpx");
    QVERIFY(writeFile(source, waypointGroupGpx));
    QVERIFY(tracks.importGpx(QUrl::fromLocalFile(source)));
    QVERIFY(tracks.importGpx(QUrl::fromLocalFile(source), "Trips"));

    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{"width", 390}, {"height", 720},
                                          {"tracks", QVariant::fromValue(&tracks)}},
                                  MainWindowReady::ActiveMaximized);
    QVERIFY(window);
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    auto *touch = QTest::createTouchDevice();
    const auto tap = [window, touch](const QPoint &position) {
        QTest::touchEvent(window, touch).press(0, position, window);
        QTest::touchEvent(window, touch).release(0, position, window);
    };
    const auto trigger = [window](const char *name) {
        auto *action = window->findChild<QObject *>(QString::fromLatin1(name));
        return action && QMetaObject::invokeMethod(action, "trigger");
    };
    const auto selectAll = [&] {
        QTRY_VERIFY(item("tracksPage") && !item("tracksPage")->property("selecting").toBool());
        QTRY_VERIFY(!window->findChild<QObject *>(QStringLiteral("batchTrackAppearance"))
                    || !window->findChild<QObject *>(QStringLiteral("batchTrackAppearance"))->property("visible").toBool());
        waitForLayers(window);
        if (QTest::currentTestFailed()) return;
        QVERIFY(trigger("selectTracksAction"));
        QTRY_VERIFY(item("selectAllTracks") && item("selectAllTracks")->isVisible());
        QTRY_VERIFY(window->contentItem()->contains(sceneCenter(item("selectAllTracks"))));
        // Wait for the newly inserted selection toolbar to reach a rendered frame.
        window->grabWindow();
        tap(sceneCenter(item("selectAllTracks")));
        QTRY_COMPARE(item("tracksPage")->property("selectionCount").toInt(), 2);
        QTRY_VERIFY(item("selectedTracksOptions") && item("selectedTracksOptions")->isVisible());
    };
    QVERIFY(trigger("tracksAction"));
    waitForLayers(window);
    if (QTest::currentTestFailed()) return;
    QTRY_VERIFY(item("trackEntry") && item("trackEntry")->isVisible());
    tap(item("trackEntry")->mapToScene(QPointF(40, item("trackEntry")->height() / 2)).toPoint());
    QTRY_VERIFY(item("editTrackActivity") && item("editTrackActivity")->isVisible());
    waitForLayers(window);
    if (QTest::currentTestFailed()) return;
    window->resize(580, 220);
    QTRY_COMPARE(window->height(), 220);
    tap(sceneCenter(item("editTrackActivity")));
    QTRY_VERIFY(item("searchTrackActivities") && item("searchTrackActivities")->isVisible());
    QTRY_VERIFY(item("compactActivityCancel") && item("compactActivityCancel")->isVisible());
    QTRY_VERIFY(item("trackActivity-car") && item("trackActivity-car")->isVisible());
    auto *car = item("trackActivity-car");
    auto *cancel = item("compactActivityCancel");
    QPointF carCenter, cancelCenter;
    QTRY_VERIFY(CheckedTouch::centerVisibleThroughClips(car, carCenter));
    QVERIFY(CheckedTouch::centerVisibleThroughClips(cancel, cancelCenter));
    QVERIFY(!car->mapRectToScene(car->boundingRect()).intersects(cancel->mapRectToScene(cancel->boundingRect())));
    // Both ends of the first row select Car, without activating Cancel.
    const QPoint left = car->mapToScene(QPointF(8, car->height() / 2)).toPoint();
    tap(left);
    QTRY_COMPARE(tracks.activity(tracks.rowForFile("River.gpx")), QStringLiteral("car"));
    QTRY_VERIFY(!item("searchTrackActivities") || !item("searchTrackActivities")->isVisible());
    revealControl(item("editTrackActivity"));
    QPointF activityCenter;
    QTRY_VERIFY(CheckedTouch::centerVisibleThroughClips(item("editTrackActivity"), activityCenter));
    tap(sceneCenter(item("editTrackActivity")));
    QTRY_VERIFY(item("trackActivity-car") && item("trackActivity-car")->isVisible());
    QTRY_VERIFY(item("searchTrackActivities")->hasActiveFocus());
    window->grabWindow();
    car = item("trackActivity-car");
    QTRY_VERIFY(CheckedTouch::centerVisibleThroughClips(car, carCenter));
    auto *page = item("trackOverviewPage");
    QVERIFY(page);
    const auto identity = page->property("entryIdentity");
    const auto revision = page->property("overviewRevision").toInt();
    QSignalSpy carClicked(car, SIGNAL(clicked()));
    QVERIFY(carClicked.isValid());
    auto *bar = item("trackActivityScrollBar");
    QVERIFY(bar);
    const QPoint right = qEnvironmentVariableIsEmpty("OSMLIN_BREEZE_PREVIEW")
        ? car->mapToScene(QPointF(car->width() - 8, car->height() / 2)).toPoint()
        : QPoint(510, 124);
    qInfo() << "Fixed app touch" << right
            << "window" << window->size()
            << "car" << car->mapRectToScene(car->boundingRect())
            << "scrollbar" << bar->mapRectToScene(bar->boundingRect())
            << "style" << qEnvironmentVariable("QT_QUICK_CONTROLS_STYLE")
            << "mobile" << qEnvironmentVariable("QT_QUICK_CONTROLS_MOBILE")
            << "theme" << qEnvironmentVariable("OSMLIN_BREEZE_PREVIEW");
    QVERIFY(car->contains(car->mapFromScene(right)));
    QVERIFY(!bar->contains(bar->mapFromScene(right)));
    tap(right);
    QTRY_VERIFY(!item("searchTrackActivities") || !item("searchTrackActivities")->isVisible());
    QCOMPARE(carClicked.count(), 1);
    QCOMPARE(page->property("entryIdentity"), identity);
    QCOMPARE(page->property("overviewRevision").toInt(), revision + 1);
    QCOMPARE(tracks.activity(tracks.rowForFile("River.gpx")), QStringLiteral("car"));
    revealControl(item("editTrackActivity"));
    QTRY_VERIFY(CheckedTouch::centerVisibleThroughClips(item("editTrackActivity"), activityCenter));
    tap(sceneCenter(item("editTrackActivity")));
    QTRY_VERIFY(item("compactActivityCancel") && item("compactActivityCancel")->isVisible());
    auto *popup = page->findChild<QObject *>(QStringLiteral("trackActivityDialog"));
    QVERIFY(popup);
    QTRY_VERIFY(popup->property("opened").toBool());
    auto *none = item("clearTrackActivity");
    QVERIFY(none);
    QSignalSpy noneClicked(none, SIGNAL(clicked()));
    QVERIFY(noneClicked.isValid());
    QSignalSpy aboutToShow(popup, SIGNAL(aboutToShow()));
    QSignalSpy aboutToHide(popup, SIGNAL(aboutToHide()));
    QSignalSpy opened(popup, SIGNAL(opened()));
    QSignalSpy closed(popup, SIGNAL(closed()));
    QVERIFY(aboutToShow.isValid());
    QVERIFY(aboutToHide.isValid());
    QVERIFY(opened.isValid());
    QVERIFY(closed.isValid());
    const auto beforeEscape = page->property("overviewRevision").toInt();
    const QPoint reopen = sceneCenter(item("editTrackActivity"));
    QTest::keyClick(window, Qt::Key_Escape);
    QVERIFY(!popup->property("opened").toBool());
    QVERIFY(QMetaObject::invokeMethod(none, "clicked"));
    QCOMPARE(page->property("overviewRevision").toInt(), beforeEscape);
    tap(reopen);
    // The synthetic signal above is observed but cannot write while the popup exits.
    QCOMPARE(noneClicked.count(), 1);
    QCOMPARE(page->property("overviewRevision").toInt(), beforeEscape);
    QCOMPARE(tracks.activity(tracks.rowForFile("River.gpx")), QStringLiteral("car"));
    QCOMPARE(aboutToHide.count(), 1);
    QTRY_COMPARE(closed.count(), 1);
    QVERIFY(aboutToShow.count() <= 1);
    qInfo() << "Rapid reopen before settled closure:" << (aboutToShow.count() == 1);
    if (aboutToShow.count() == 0) {
        QVERIFY(!popup->property("visible").toBool());
        tap(reopen);
    }
    QTRY_VERIFY(popup->property("opened").toBool());
    QCOMPARE(aboutToShow.count(), 1);
    QCOMPARE(opened.count(), 1);
    QTRY_VERIFY(item("compactActivityCancel") && item("compactActivityCancel")->isVisible());
    QVERIFY(CheckedTouch::tapControl(window, touch, item("compactActivityCancel")));
    QTRY_VERIFY(!item("searchTrackActivities") || !item("searchTrackActivities")->isVisible());
    QCOMPARE(tracks.activity(tracks.rowForFile("River.gpx")), QStringLiteral("car"));
    // A settled reopen is independent of the preceding rapid attempt.
    tap(reopen);
    QTRY_VERIFY(popup->property("opened").toBool());
    QCOMPARE(page->property("overviewRevision").toInt(), beforeEscape);
    QCOMPARE(tracks.activity(tracks.rowForFile("River.gpx")), QStringLiteral("car"));
    auto *results = item("trackActivityResults");
    bar = item("trackActivityScrollBar");
    QVERIFY(results);
    QVERIFY(bar);
    QTRY_VERIFY(bar->property("size").toReal() < 1.0);
    const QPoint barTop = bar->mapToScene(QPointF(bar->width() / 2, bar->height() * 0.1)).toPoint();
    const QPoint barBottom = bar->mapToScene(QPointF(bar->width() / 2, bar->height() * 0.8)).toPoint();
    QTest::touchEvent(window, touch).press(0, barTop, window);
    QTest::touchEvent(window, touch).move(0, barBottom, window);
    QTest::touchEvent(window, touch).release(0, barBottom, window);
    QTRY_VERIFY(results->property("contentY").toReal() > 0);
    QVERIFY(CheckedTouch::tapControl(window, touch, item("compactActivityCancel")));
    QTRY_VERIFY(!popup->property("visible").toBool());
    QCOMPARE(tracks.activity(tracks.rowForFile("River.gpx")), QStringLiteral("car"));
    window->resize(390, 720);
    QTRY_COMPARE(window->height(), 720);
    revealControl(item("editTrackActivity"));
    QTRY_VERIFY(CheckedTouch::centerVisibleThroughClips(item("editTrackActivity"), activityCenter));
    tap(sceneCenter(item("editTrackActivity")));
    QTRY_VERIFY(item("searchTrackActivities") && item("searchTrackActivities")->isVisible());
    QTRY_VERIFY(item("searchTrackActivities")->hasActiveFocus());
    QVERIFY(item("searchTrackActivities")->setProperty("text", QStringLiteral("no such activity xyz")));
    QTRY_VERIFY(item("noTrackActivities") && item("noTrackActivities")->isVisible());
    none = item("clearTrackActivity");
    QVERIFY(none && !none->isVisible());
    const auto beforeFilteredClear = page->property("overviewRevision").toInt();
    QVERIFY(QMetaObject::invokeMethod(none, "clicked"));
    QCOMPARE(page->property("overviewRevision").toInt(), beforeFilteredClear);
    QCOMPARE(tracks.activity(tracks.rowForFile("River.gpx")), QStringLiteral("car"));
    QTest::keyClick(window, Qt::Key_Down);
    QVERIFY(item("searchTrackActivities")->hasActiveFocus());
    QVERIFY(item("searchTrackActivities")->setProperty("text", QString()));
    auto *activityResults = item("trackActivityResults");
    QTRY_VERIFY(activityResults && activityResults->property("count").toInt() > 1);
    none = item("clearTrackActivity");
    QTRY_VERIFY(none && none->isVisible());
    QPointF noneCenter;
    QTRY_VERIFY(CheckedTouch::centerVisibleThroughClips(none, noneCenter));
    QTRY_VERIFY(activityResults->property("atYBeginning").toBool());
    QTest::keyClick(window, Qt::Key_Down);
    QTRY_VERIFY(activityResults->hasActiveFocus());
    QCOMPARE(activityResults->property("currentIndex").toInt(), 0);
    QTest::keyClick(window, Qt::Key_Down);
    QTRY_COMPARE(activityResults->property("currentIndex").toInt(), 1);
    QTest::keyClick(window, Qt::Key_Up);
    QTRY_COMPARE(activityResults->property("currentIndex").toInt(), 0);
    QTest::keyClick(window, Qt::Key_Up);
    QTRY_VERIFY(item("searchTrackActivities")->hasActiveFocus());
    // The clear choice is reachable independently of the ListView's arrow navigation.
    none = item("clearTrackActivity");
    QVERIFY(none);
    auto *accessibleNone = QAccessible::queryAccessibleInterface(none);
    QVERIFY(accessibleNone);
    QCOMPARE(accessibleNone->object(), none);
    QCOMPARE(accessibleNone->role(), QAccessible::Button);
    QCOMPARE(accessibleNone->text(QAccessible::Name), QStringLiteral("None"));
    auto *noneAction = accessibleNone->actionInterface();
    QVERIFY(noneAction);
    QVERIFY(noneAction->actionNames().contains(QAccessibleActionInterface::pressAction()));
    for (int i = 0; i < 30 && !none->hasActiveFocus(); ++i)
        QTest::keyClick(window, Qt::Key_Tab);
    QVERIFY(none->hasActiveFocus());
    const auto beforeKeyboardClear = page->property("overviewRevision").toInt();
    QTest::keyClick(window, Qt::Key_Space);
    QTRY_VERIFY(!popup->property("visible").toBool());
    QCOMPARE(page->property("overviewRevision").toInt(), beforeKeyboardClear + 1);
    QCOMPARE(tracks.activity(tracks.rowForFile("River.gpx")), QString());
    noneAction->doAction(QAccessibleActionInterface::pressAction());
    QCOMPARE(page->property("overviewRevision").toInt(), beforeKeyboardClear + 1);
    tap(sceneCenter(item("editTrackActivity")));
    QTRY_VERIFY(popup->property("opened").toBool());
    QVERIFY(item("searchTrackActivities")->setProperty("text", QStringLiteral("Car")));
    QTRY_VERIFY(item("trackActivity-car") && item("trackActivity-car")->isVisible());
    QVERIFY(CheckedTouch::tapControl(window, touch, item("trackActivity-car")));
    QTRY_VERIFY(!popup->property("visible").toBool());
    QCOMPARE(tracks.activity(tracks.rowForFile("River.gpx")), QStringLiteral("car"));
    QCOMPARE(page->property("entryIdentity"), identity);
    tap(sceneCenter(item("editTrackActivity")));
    QTRY_VERIFY(popup->property("opened").toBool());
    none = item("clearTrackActivity");
    QVERIFY(none);
    accessibleNone = QAccessible::queryAccessibleInterface(none);
    QVERIFY(accessibleNone && accessibleNone->actionInterface());
    const auto beforeAccessibleClear = page->property("overviewRevision").toInt();
    accessibleNone->actionInterface()->doAction(QAccessibleActionInterface::pressAction());
    QTRY_VERIFY(!popup->property("visible").toBool());
    QCOMPARE(page->property("overviewRevision").toInt(), beforeAccessibleClear + 1);
    QCOMPARE(page->property("entryIdentity"), identity);
    QCOMPARE(tracks.activity(tracks.rowForFile("River.gpx")), QString());
    tap(sceneCenter(item("editTrackActivity")));
    QTRY_VERIFY(popup->property("opened").toBool());
    QVERIFY(item("searchTrackActivities")->setProperty("text", QStringLiteral("Off-Road")));
    QTRY_VERIFY(item("trackActivity-off_road") && item("trackActivity-off_road")->isVisible());
    saveScreenshot(window, QStringLiteral("phone-track-activity.png"));
    tap(sceneCenter(item("trackActivity-off_road")));
    QTRY_COMPARE(tracks.activity(tracks.rowForFile("River.gpx")), QStringLiteral("off_road"));
    QTRY_COMPARE(item("editTrackActivity")->property("text").toString(), QStringLiteral("Activity: Off-Road"));
    QTRY_VERIFY(!item("searchTrackActivities") || !item("searchTrackActivities")->isVisible());
    tap(sceneCenter(item("editTrackActivity")));
    QTRY_VERIFY(item("searchTrackActivities") && item("searchTrackActivities")->isVisible());
    QVERIFY(item("searchTrackActivities")->setProperty("text", QStringLiteral("Hiking")));
    QTRY_VERIFY(item("trackActivity-hiking") && item("trackActivity-hiking")->isVisible());
    item("searchTrackActivities")->forceActiveFocus();
    QTest::keyClick(window, Qt::Key_Down);
    QTest::keyClick(window, Qt::Key_Return);
    QTRY_COMPARE(tracks.activity(tracks.rowForFile("River.gpx")), QStringLiteral("hiking"));
    QTRY_COMPARE(item("editTrackActivity")->property("text").toString(), QStringLiteral("Activity: Hiking"));
    QTRY_VERIFY(!item("searchTrackActivities") || !item("searchTrackActivities")->isVisible());
    QVERIFY(trigger("closeTrackOverviewAction"));
    QTRY_VERIFY(!item("editTrackActivity") || !item("editTrackActivity")->isVisible());

    selectAll();
    if (QTest::currentTestFailed()) return;
    tap(sceneCenter(item("selectedTracksOptions")));
    QTRY_VERIFY(item("setSelectedTrackActivity") && item("setSelectedTrackActivity")->isVisible());
    tap(sceneCenter(item("setSelectedTrackActivity")));
    QTRY_VERIFY(item("searchTrackActivities") && item("searchTrackActivities")->isVisible());
    QTRY_VERIFY(item("searchTrackActivities")->hasActiveFocus());
    QVERIFY(item("searchTrackActivities")->setProperty("text", QStringLiteral("Driving")));
    QTRY_VERIFY(item("trackActivity-car") && item("trackActivity-car")->isVisible()
                && window->contentItem()->contains(sceneCenter(item("trackActivity-car"))));
    const auto missingTrack = directory.filePath("tracks/Trips/River.gpx");
    const auto savedTrack = directory.filePath("temporarily-missing.gpx");
    QVERIFY(QFile::rename(missingTrack, savedTrack));
    window->grabWindow();
    tap(sceneCenter(item("trackActivity-car")));
    QTRY_VERIFY(item("trackActivityError") && item("trackActivityError")->isVisible());
    auto *activityError = QAccessible::queryAccessibleInterface(item("trackActivityError"));
    QVERIFY(activityError);
    QCOMPARE(activityError->role(), QAccessible::AlertMessage);
    QVERIFY(!activityError->text(QAccessible::Name).isEmpty());
    QCOMPARE(activityError->text(QAccessible::Name), item("trackActivityError")->property("text").toString());
    QCOMPARE(tracks.activity(tracks.rowForFile("River.gpx")), QStringLiteral("car"));
    QVERIFY(QFile::rename(savedTrack, missingTrack));
    tap(sceneCenter(item("trackActivity-car")));
    QTRY_COMPARE(tracks.activity(tracks.rowForFile("Trips/River.gpx")), QStringLiteral("car"));
    QTRY_VERIFY(!item("trackActivityError") || !item("trackActivityError")->isVisible());
    selectAll();
    if (QTest::currentTestFailed()) return;
    tap(sceneCenter(item("selectedTracksOptions")));
    QTRY_VERIFY(item("setSelectedTrackAppearance") && item("setSelectedTrackAppearance")->isVisible());
    tap(sceneCenter(item("setSelectedTrackAppearance")));
    QTRY_VERIFY(item("batchTrackWidth") && item("batchTrackWidth")->isVisible());
    auto *color = item("batchTrackColor");
    QVERIFY(color);
    auto *accessibleColor = QAccessible::queryAccessibleInterface(color);
    QVERIFY(accessibleColor);
    QCOMPARE(accessibleColor->role(), QAccessible::ComboBox);
    QCOMPARE(accessibleColor->text(QAccessible::Name), QStringLiteral("Track color"));
    auto *coloring = item("batchTrackColoring");
    QVERIFY(coloring);
    auto *accessibleColoring = QAccessible::queryAccessibleInterface(coloring);
    QVERIFY(accessibleColoring);
    QCOMPARE(accessibleColoring->role(), QAccessible::ComboBox);
    QCOMPARE(accessibleColoring->text(QAccessible::Name), QStringLiteral("Track coloring"));
    tap(sceneCenter(coloring));
    QTRY_VERIFY(item("batchTrackColoring-elevation") && item("batchTrackColoring-elevation")->isVisible());
    tap(sceneCenter(item("batchTrackColoring-elevation")));
    QTRY_VERIFY(item("batchTrackPalette") && item("batchTrackPalette")->isVisible());
    auto *accessiblePalette = QAccessible::queryAccessibleInterface(item("batchTrackPalette"));
    QVERIFY(accessiblePalette);
    QCOMPARE(accessiblePalette->role(), QAccessible::ComboBox);
    QCOMPARE(accessiblePalette->text(QAccessible::Name), QStringLiteral("Track gradient palette"));
    tap(sceneCenter(item("batchTrackPalette")));
    QTRY_VERIFY(item("batchTrackPalette-test") && item("batchTrackPalette-test")->isVisible());
    tap(sceneCenter(item("batchTrackPalette-test")));
    QTRY_COMPARE(item("batchTrackPalette")->property("currentValue").toString(), QStringLiteral("test"));
    saveScreenshot(window, QStringLiteral("phone-batch-track-palette.png"));
    tap(sceneCenter(item("batchTrackWidth")));
    auto *combo = item("batchTrackWidth");
    auto *accessibleWidth = QAccessible::queryAccessibleInterface(combo);
    QVERIFY(accessibleWidth);
    QCOMPARE(accessibleWidth->role(), QAccessible::ComboBox);
    QCOMPARE(accessibleWidth->text(QAccessible::Name), QStringLiteral("Track width"));
    QTRY_VERIFY(item("batchTrackWidth-bold") && item("batchTrackWidth-bold")->isVisible());
    window->grabWindow();
    tap(sceneCenter(item("batchTrackWidth-bold")));
    QTRY_COMPARE(combo->property("currentIndex").toInt(), 4);
    auto *customWidth = item("batchCustomTrackWidth");
    QVERIFY(customWidth);
    QVERIFY(!customWidth->isVisible());
    combo->forceActiveFocus();
    QTRY_VERIFY(combo->hasActiveFocus());
    QTest::keyClick(window, Qt::Key_Space);
    QTest::keyClick(window, Qt::Key_Down);
    QTest::keyClick(window, Qt::Key_Return);
    QTRY_COMPARE(combo->property("currentValue").toString(), QStringLiteral("custom"));
    QTRY_VERIFY(customWidth->isVisible());
    auto *accessibleCustomWidth = QAccessible::queryAccessibleInterface(customWidth);
    QVERIFY(accessibleCustomWidth);
    QCOMPARE(accessibleCustomWidth->role(), QAccessible::SpinBox);
    QCOMPARE(accessibleCustomWidth->text(QAccessible::Name), QStringLiteral("Custom track width"));
    QTest::keyClick(window, Qt::Key_Tab);
    QTRY_VERIFY(customWidth->hasActiveFocus() || customWidth->isAncestorOf(window->activeFocusItem()));
    QCOMPARE(customWidth->property("value").toInt(), 6);
    QTest::keyClick(window, Qt::Key_Up);
    QTRY_COMPARE(customWidth->property("value").toInt(), 7);
    auto *batchScroll = item("batchTrackAppearanceScroll");
    QVERIFY(batchScroll);
    auto *batchFlick = batchScroll->property("contentItem").value<QQuickItem *>();
    QVERIFY(batchFlick);
    const QPoint scrollStart = batchScroll->mapToScene({batchScroll->width() * .5, batchScroll->height() - 40}).toPoint();
    const QPoint scrollEnd = scrollStart - QPoint(0, 250);
    QTest::touchEvent(window, touch).press(0, scrollStart, window);
    QTest::touchEvent(window, touch).move(0, scrollEnd, window);
    QTest::touchEvent(window, touch).release(0, scrollEnd, window);
    const auto revealBatch = [&](const char *name) {
        auto *control = item(name);
        QVERIFY(control);
        batchFlick->setProperty("contentY", qMax(0.0, control->y() - 50));
        QTRY_VERIFY(control->isVisible() && window->contentItem()->contains(sceneCenter(control)));
    };
    revealBatch("batchTrackLineStyle");
    if (QTest::currentTestFailed()) return;
    auto *lineStyle = item("batchTrackLineStyle");
    auto *accessibleLineStyle = QAccessible::queryAccessibleInterface(lineStyle);
    QVERIFY(accessibleLineStyle);
    QCOMPARE(accessibleLineStyle->role(), QAccessible::ComboBox);
    QCOMPARE(accessibleLineStyle->text(QAccessible::Name), QStringLiteral("Track line style"));
    QCOMPARE(lineStyle->property("currentValue").toString(), QStringLiteral("solid"));
    lineStyle->forceActiveFocus();
    QTRY_VERIFY(lineStyle->hasActiveFocus());
    QTest::keyClick(window, Qt::Key_Space);
    QTest::keyClick(window, Qt::Key_Down);
    QTest::keyClick(window, Qt::Key_Up);
    QTest::keyClick(window, Qt::Key_Return);
    QTRY_COMPARE(lineStyle->property("currentValue").toString(), QStringLiteral("solid"));
    revealBatch("batchTrackArrows");
    if (QTest::currentTestFailed()) return;
    auto *arrows = item("batchTrackArrows");
    auto *accessibleArrows = QAccessible::queryAccessibleInterface(arrows);
    QVERIFY(accessibleArrows);
    QCOMPARE(accessibleArrows->role(), QAccessible::ComboBox);
    QCOMPARE(accessibleArrows->text(QAccessible::Name), QStringLiteral("Track direction arrows"));
    tap(sceneCenter(arrows));
    QTRY_VERIFY(item("batchTrackArrows-show") && item("batchTrackArrows-show")->isVisible());
    tap(sceneCenter(item("batchTrackArrows-show")));
    QTRY_COMPARE(arrows->property("currentValue").toString(), QStringLiteral("show"));
    revealBatch("batchTrackEndpoints");
    if (QTest::currentTestFailed()) return;
    auto *endpoints = item("batchTrackEndpoints");
    auto *accessibleEndpoints = QAccessible::queryAccessibleInterface(endpoints);
    QVERIFY(accessibleEndpoints);
    QCOMPARE(accessibleEndpoints->role(), QAccessible::ComboBox);
    QCOMPARE(accessibleEndpoints->text(QAccessible::Name), QStringLiteral("Track start and finish"));
    tap(sceneCenter(endpoints));
    QTRY_VERIFY(item("batchTrackEndpoints-hide") && item("batchTrackEndpoints-hide")->isVisible());
    tap(sceneCenter(item("batchTrackEndpoints-hide")));
    QTRY_COMPARE(item("batchTrackEndpoints")->property("currentValue").toString(), QStringLiteral("hide"));
    revealBatch("batchTrack3d");
    if (QTest::currentTestFailed()) return;
    auto *visualization = item("batchTrack3d");
    auto *accessibleVisualization = QAccessible::queryAccessibleInterface(visualization);
    QVERIFY(accessibleVisualization);
    QCOMPARE(accessibleVisualization->role(), QAccessible::ComboBox);
    QCOMPARE(accessibleVisualization->text(QAccessible::Name), QStringLiteral("Track 3D visualization"));
    tap(sceneCenter(visualization));
    QTRY_VERIFY(item("batchTrack3d-fixed_height") && item("batchTrack3d-fixed_height")->isVisible());
    tap(sceneCenter(item("batchTrack3d-fixed_height")));
    QTRY_COMPARE(item("batchTrack3d")->property("currentValue").toString(), QStringLiteral("fixed_height"));
    for (const auto &entry : {qMakePair("batchTrack3dLine", "Track 3D line position"),
                              qMakePair("batchTrack3dWall", "Track 3D wall color")}) {
        revealBatch(entry.first);
        if (QTest::currentTestFailed()) return;
        auto *control = item(entry.first);
        auto *accessible = QAccessible::queryAccessibleInterface(control);
        QVERIFY(accessible);
        QCOMPARE(accessible->role(), QAccessible::ComboBox);
        QCOMPARE(accessible->text(QAccessible::Name), QString::fromLatin1(entry.second));
        QCOMPARE(control->property("currentValue").toString(), QStringLiteral("unchanged"));
        control->forceActiveFocus();
        QTRY_VERIFY(control->hasActiveFocus());
        QTest::keyClick(window, Qt::Key_Space);
        QTest::keyClick(window, Qt::Key_Down);
        QTest::keyClick(window, Qt::Key_Return);
    }
    QTRY_COMPARE(item("batchTrack3dLine")->property("currentValue").toString(), QStringLiteral("top"));
    QTRY_COMPARE(item("batchTrack3dWall")->property("currentValue").toString(), QStringLiteral("none"));
    for (const auto &entry : {
             qMakePair("batchTrack3dHeight", "Track wall height in meters"),
             qMakePair("batchTrack3dScale", "Track vertical exaggeration in tenths")}) {
        auto *control = item(entry.first);
        QVERIFY(control);
        QVERIFY(!control->isEnabled());
        auto *accessible = QAccessible::queryAccessibleInterface(control);
        QVERIFY(accessible);
        QCOMPARE(accessible->role(), QAccessible::SpinBox);
        QCOMPARE(accessible->text(QAccessible::Name), QString::fromLatin1(entry.second));
    }
    for (const auto &entry : {qMakePair("batchTrack3dHeightEnabled", "batchTrack3dHeight"),
                              qMakePair("batchTrack3dScaleEnabled", "batchTrack3dScale")}) {
        revealBatch(entry.first);
        if (QTest::currentTestFailed()) return;
        auto *toggle = item(entry.first);
        auto *control = item(entry.second);
        QVERIFY(control);
        toggle->forceActiveFocus();
        QTRY_VERIFY(toggle->hasActiveFocus());
        QTest::keyClick(window, Qt::Key_Space);
        QTRY_VERIFY(control->isEnabled());
        QTest::keyClick(window, Qt::Key_Tab);
        QTRY_VERIFY(control->hasActiveFocus() || control->isAncestorOf(window->activeFocusItem()));
        QTest::keyClick(window, Qt::Key_Up);
    }
    QTRY_COMPARE(item("batchTrack3dHeight")->property("value").toInt(), 1001);
    QTRY_COMPARE(item("batchTrack3dScale")->property("value").toInt(), 11);
    revealBatch("batchTrackSplit");
    if (QTest::currentTestFailed()) return;
    auto *split = item("batchTrackSplit");
    auto *accessibleSplit = QAccessible::queryAccessibleInterface(split);
    QVERIFY(accessibleSplit);
    QCOMPARE(accessibleSplit->role(), QAccessible::ComboBox);
    QCOMPARE(accessibleSplit->text(QAccessible::Name), QStringLiteral("Track split"));
    auto *interval = item("batchTrackSplitInterval");
    QVERIFY(interval);
    QVERIFY(!interval->isVisible());
    split->forceActiveFocus();
    QTRY_VERIFY(split->hasActiveFocus());
    QTest::keyClick(window, Qt::Key_Space);
    QTest::keyClick(window, Qt::Key_Down);
    QTest::keyClick(window, Qt::Key_Down);
    QTest::keyClick(window, Qt::Key_Return);
    QTRY_COMPARE(split->property("currentValue").toString(), QStringLiteral("distance"));
    QTRY_VERIFY(interval->isVisible());
    auto *accessibleInterval = QAccessible::queryAccessibleInterface(interval);
    QVERIFY(accessibleInterval);
    QCOMPARE(accessibleInterval->role(), QAccessible::SpinBox);
    QCOMPARE(accessibleInterval->text(QAccessible::Name), QStringLiteral("Track split interval in meters"));
    QTest::keyClick(window, Qt::Key_Space);
    QTest::keyClick(window, Qt::Key_Down);
    QTest::keyClick(window, Qt::Key_Return);
    QTRY_COMPARE(split->property("currentValue").toString(), QStringLiteral("time"));
    QCOMPARE(accessibleInterval->text(QAccessible::Name), QStringLiteral("Track split interval in seconds"));
    QTest::keyClick(window, Qt::Key_Space);
    QTest::keyClick(window, Qt::Key_Up);
    QTest::keyClick(window, Qt::Key_Return);
    QTRY_COMPARE(split->property("currentValue").toString(), QStringLiteral("distance"));
    QTest::keyClick(window, Qt::Key_Tab);
    QTRY_VERIFY(interval->hasActiveFocus() || interval->isAncestorOf(window->activeFocusItem()));
    QCOMPARE(interval->property("value").toInt(), 1000);
    QTest::keyClick(window, Qt::Key_Up);
    QTRY_COMPARE(interval->property("value").toInt(), 1001);
    auto *applyAppearance = item("applyBatchTrackAppearance");
    QVERIFY(applyAppearance);
    const auto scrollToApply = [&](const char *capture) {
        const auto start = batchScroll->mapToScene({batchScroll->width() - 45, batchScroll->height() - 35}).toPoint();
        const auto end = batchScroll->mapToScene({batchScroll->width() - 45, 35}).toPoint();
        QTest::touchEvent(window, touch).press(0, start, window);
        QTest::touchEvent(window, touch).move(0, end, window);
        QTest::touchEvent(window, touch).release(0, end, window);
        const bool settled = QTest::qWaitFor([&] { return !batchFlick->property("moving").toBool(); }, 5000);
        saveScreenshot(window, QString::fromLatin1(capture));
        return settled;
    };
    QVERIFY(scrollToApply("phone-batch-apply-first-swipe.png"));
    QTRY_VERIFY(batchScroll->contains(batchScroll->mapFromScene(sceneCenter(applyAppearance))));
    QCOMPARE(split->property("currentValue").toString(), QStringLiteral("distance"));
    QCOMPARE(interval->property("value").toInt(), 1001);
    saveScreenshot(window, QStringLiteral("phone-batch-track-appearance.png"));
    const auto settings = directory.filePath(QStringLiteral("tracks/selection.ini"));
    QVERIFY(!QFile::exists(settings));
    QVERIFY(QDir().mkdir(settings));
    QSignalSpy applyClicks(applyAppearance, SIGNAL(clicked()));
    QVERIFY(applyClicks.isValid());
    tap(sceneCenter(applyAppearance));
    auto *appearanceError = item("batchTrackAppearanceError");
    saveScreenshot(window, QStringLiteral("phone-batch-apply-first-tap.png"));
    QTRY_VERIFY(appearanceError && appearanceError->isVisible());
    QCOMPARE(applyClicks.count(), 1);
    QCOMPARE(item("tracksPage")->property("selectionCount").toInt(), 2);
    QCOMPARE(combo->property("currentValue").toString(), QStringLiteral("custom"));
    QCOMPARE(customWidth->property("value").toInt(), 7);
    QCOMPARE(item("batchTrack3dHeight")->property("value").toInt(), 1001);
    QCOMPARE(item("batchTrack3dScale")->property("value").toInt(), 11);
    auto *accessibleAppearanceError = QAccessible::queryAccessibleInterface(appearanceError);
    QVERIFY(accessibleAppearanceError);
    QCOMPARE(accessibleAppearanceError->role(), QAccessible::AlertMessage);
    QCOMPARE(accessibleAppearanceError->text(QAccessible::Name), tracks.error());
    QVERIFY(QDir().rmdir(settings));
    QTRY_VERIFY(!appearanceError->property("animating").toBool());
    QVERIFY(scrollToApply("phone-batch-apply-retry-swipe.png"));
    QTRY_VERIFY(batchScroll->contains(batchScroll->mapFromScene(sceneCenter(applyAppearance))));
    QCOMPARE(split->property("currentValue").toString(), QStringLiteral("distance"));
    QCOMPARE(interval->property("value").toInt(), 1001);
    QTRY_VERIFY(applyAppearance->isVisible() && applyAppearance->isEnabled()
                && window->contentItem()->contains(sceneCenter(applyAppearance)));
    tap(sceneCenter(applyAppearance));
    QTRY_COMPARE(applyClicks.count(), 2);
    QTRY_VERIFY(!item("tracksPage")->property("selecting").toBool());
    QTRY_COMPARE(tracks.appearance(tracks.rowForFile("Trips/River.gpx")).value("width").toString(),
                 QStringLiteral("7"));
    QCOMPARE(tracks.appearance(tracks.rowForFile("River.gpx")).value("width").toString(), QStringLiteral("7"));
    checkSavedColoring(directory, QStringLiteral("elevation"));
    if (QTest::currentTestFailed())
        return;
    const auto openColoring = [&] {
        selectAll();
        if (QTest::currentTestFailed()) return;
        tap(sceneCenter(item("selectedTracksOptions")));
        QTRY_VERIFY(item("setSelectedTrackAppearance") && item("setSelectedTrackAppearance")->isVisible());
        tap(sceneCenter(item("setSelectedTrackAppearance")));
        QTRY_VERIFY(item("batchTrackColoring") && item("batchTrackColoring")->isVisible());
        QCOMPARE(item("batchTrackColoring")->property("currentValue").toString(), QStringLiteral("unchanged"));
        QCOMPARE(item("batchTrackWidth")->property("currentValue").toString(), QStringLiteral("unchanged"));
        QCOMPARE(item("batchTrack3dHeightEnabled")->property("checked").toBool(), false);
        QCOMPARE(item("batchTrack3dHeight")->property("value").toInt(), 1000);
        QCOMPARE(item("batchTrack3dScaleEnabled")->property("checked").toBool(), false);
        QCOMPARE(item("batchTrack3dScale")->property("value").toInt(), 10);
        tap(sceneCenter(item("batchTrackColoring")));
    };
    const auto applyColoring = [&] {
        auto *scroll = item("batchTrackAppearanceScroll");
        QVERIFY(scroll);
        auto *flick = scroll->property("contentItem").value<QQuickItem *>();
        QVERIFY(flick);
        flick->setProperty("contentY", flick->property("contentHeight").toReal() - flick->height());
        QTRY_VERIFY(item("applyBatchTrackAppearance")
                    && window->contentItem()->contains(sceneCenter(item("applyBatchTrackAppearance"))));
        tap(sceneCenter(item("applyBatchTrackAppearance")));
    };
    openColoring();
    if (QTest::currentTestFailed()) return;
    QTRY_VERIFY(item("batchTrackColoring-routeInfo_surface") && item("batchTrackColoring-routeInfo_surface")->isVisible());
    tap(sceneCenter(item("batchTrackColoring-routeInfo_surface")));
    QTRY_COMPARE(item("batchTrackColoring")->property("currentValue").toString(), QStringLiteral("routeInfo_surface"));
    saveScreenshot(window, QStringLiteral("phone-batch-track-surface.png"));
    applyColoring();
    if (QTest::currentTestFailed()) return;
    QTRY_COMPARE(tracks.appearance(tracks.rowForFile("River.gpx")).value("coloring").toString(), QStringLiteral("routeInfo_surface"));
    checkSavedColoring(directory, QStringLiteral("routeInfo_surface"));
    if (QTest::currentTestFailed())
        return;
    openColoring();
    if (QTest::currentTestFailed()) return;
    QTRY_VERIFY(item("batchTrackColoring-routeInfo_smoothness") && item("batchTrackColoring-routeInfo_smoothness")->isVisible());
    tap(sceneCenter(item("batchTrackColoring-routeInfo_smoothness")));
    QTRY_COMPARE(item("batchTrackColoring")->property("currentValue").toString(), QStringLiteral("routeInfo_smoothness"));
    saveScreenshot(window, QStringLiteral("phone-batch-track-smoothness.png"));
    applyColoring();
    if (QTest::currentTestFailed()) return;
    QTRY_COMPARE(tracks.appearance(tracks.rowForFile("Trips/River.gpx")).value("coloring").toString(),
                 QStringLiteral("routeInfo_smoothness"));
    QVERIFY(tracks.setBatchAppearance({"River.gpx"}, {{"coloring", "routeInfo_roadClass"}}));
    Tracks typesReopened(directory.filePath("tracks"));
    QCOMPARE(typesReopened.appearance(typesReopened.rowForFile("River.gpx")).value("coloring").toString(),
             QStringLiteral("routeInfo_roadClass"));
    QCOMPARE(typesReopened.appearance(typesReopened.rowForFile("Trips/River.gpx")).value("coloring").toString(),
             QStringLiteral("routeInfo_smoothness"));
    openColoring();
    if (QTest::currentTestFailed()) return;
    QTRY_VERIFY(item("batchTrackColoring-routeInfo_tracktype") && item("batchTrackColoring-routeInfo_tracktype")->isVisible());
    tap(sceneCenter(item("batchTrackColoring-routeInfo_tracktype")));
    QTRY_COMPARE(item("batchTrackColoring")->property("currentValue").toString(), QStringLiteral("routeInfo_tracktype"));
    saveScreenshot(window, QStringLiteral("phone-batch-track-firmness.png"));
    applyColoring();
    if (QTest::currentTestFailed()) return;
    QTRY_COMPARE(tracks.appearance(tracks.rowForFile("River.gpx")).value("coloring").toString(),
                 QStringLiteral("routeInfo_tracktype"));
    checkSavedColoring(directory, QStringLiteral("routeInfo_tracktype"));
    if (QTest::currentTestFailed())
        return;
    openColoring();
    if (QTest::currentTestFailed()) return;
    QTRY_VERIFY(item("batchTrackColoring-routeInfo_winter_ice_road")
                && item("batchTrackColoring-routeInfo_winter_ice_road")->isVisible());
    tap(sceneCenter(item("batchTrackColoring-routeInfo_winter_ice_road")));
    QTRY_COMPARE(item("batchTrackColoring")->property("currentValue").toString(), QStringLiteral("routeInfo_winter_ice_road"));
    saveScreenshot(window, QStringLiteral("phone-batch-track-winter.png"));
    applyColoring();
    if (QTest::currentTestFailed()) return;
    QTRY_COMPARE(tracks.appearance(tracks.rowForFile("River.gpx")).value("coloring").toString(),
                 QStringLiteral("routeInfo_winter_ice_road"));
    checkSavedColoring(directory, QStringLiteral("routeInfo_winter_ice_road"));
    if (QTest::currentTestFailed())
        return;
    QVERIFY(QFile::remove(directory.filePath("tracks/selection.ini")));
    QVERIFY(QDir().mkdir(directory.filePath("tracks/selection.ini")));
    QSignalSpy visibility(&tracks, &Tracks::visibilityChanged);
    QSignalSpy settingsChanged(&tracks, &Tracks::backupSettingsChanged);
    QVERIFY(visibility.isValid());
    QVERIFY(settingsChanged.isValid());
    const QStringList selectedFiles{"River.gpx", "Trips/River.gpx"};
    const QVariantMap timeSplit{{"type", "time"}, {"interval", 30}};
    QVERIFY(!tracks.setBatchAppearance(selectedFiles, {{"coloring", "routeInfo_surface"}, {"split", timeSplit}}));
    QCOMPARE(visibility.count(), 0);
    QCOMPARE(settingsChanged.count(), 0);
    for (const auto &file : selectedFiles) {
        const int row = tracks.rowForFile(file);
        QCOMPARE(tracks.appearance(row).value("coloring").toString(), QStringLiteral("routeInfo_winter_ice_road"));
        QCOMPARE(tracks.splitOptions(row).value("type").toString(), QStringLiteral("distance"));
        QCOMPARE(tracks.splitOptions(row).value("interval").toDouble(), 1001.0);
    }
}
