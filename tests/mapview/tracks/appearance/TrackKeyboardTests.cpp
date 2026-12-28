#include <QAccessible>
#include <QByteArray>
#include <QDir>
#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QTemporaryDir>
#include <QtTest>

#include "MapViewTest.h"
#include "mapview/TestSupport.h"
#include "fixtures/WaypointGroup.h"
#include "mapview/MainWindow.h"
#include "map/MapView.h"
#include "tracks/Tracks.h"
#include "fixtures/MapDownloadFixtures.h"

using namespace MapViewTestSupport;

void MapViewTest::trackAppearanceKeyboardFocusAndCancel()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto path = directory.filePath("tracks");
    QVERIFY(QDir().mkpath(path));
    const QByteArray gpx = R"(<gpx version="1.1" creator="test" xmlns="http://www.topografix.com/GPX/1/1"><trk><trkseg><trkpt lat="0" lon="0"/><trkpt lat="0" lon="0.004"/></trkseg></trk></gpx>)";
    QVERIFY(MapDownloadFixtures::writeFile(QDir(path).filePath("route.gpx"), gpx));
    Tracks tracks(path);
    const int row = tracks.rowForFile("route.gpx");
    QVERIFY(row >= 0);
    const auto original = tracks.appearance(row);
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("width"), 390}, {QStringLiteral("height"), 800},
                                           {QStringLiteral("tracks"), QVariant::fromValue(&tracks)}},
                                  MainWindowReady::ActiveMaximized);
    QVERIFY(window);
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    map->restoreMaps({QUrl::fromLocalFile(QStringLiteral(OSMLIN_TEST_MAP))}, {0, 0}, 16);
    QTRY_VERIFY(map->mapAvailable());
    auto *action = window->findChild<QObject *>(QStringLiteral("tracksAction"));
    QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
    auto *touch = QTest::createTouchDevice();
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    QTRY_VERIFY(item("trackEntry") && item("trackEntry")->isVisible());
    waitForLayers(window);
    const auto entry = item("trackEntry")->mapToScene(QPointF(40, item("trackEntry")->height() / 2)).toPoint();
    QTest::touchEvent(window, touch).press(0, entry, window);
    QTest::touchEvent(window, touch).release(0, entry, window);
    QTRY_VERIFY(item("trackAppearance") && item("trackAppearance")->isVisible());
    waitForLayers(window);
    auto *appearance = item("trackAppearance");
    appearance->forceActiveFocus(Qt::TabFocusReason);
    QTRY_COMPARE(window->activeFocusItem(), appearance);
    QTest::keyClick(window, Qt::Key_Space);
    QTRY_VERIFY(item("trackAppearanceScroll") && item("trackAppearanceScroll")->isVisible());

    // The popup is reparented to the overlay; locate its visual root rather than
    // assuming a particular initial focus control or QObject parent.
    auto *popup = item("trackAppearanceScroll");
    while (popup && !QByteArray(popup->metaObject()->className()).contains("PopupItem"))
        popup = popup->parentItem();
    QVERIFY2(popup, "Appearance popup visual root not found");
    const auto usableDialogFocus = [&] {
        auto *focused = window->activeFocusItem();
        if (!focused || !focused->isVisible() || !focused->isEnabled()
            || !focused->activeFocusOnTab())
            return false;
        for (auto *parent = focused; parent; parent = parent->parentItem())
            if (parent == popup)
                return true;
        return false;
    };
    // A popup focus scope may initially own focus; keyboard Tab must reach a
    // usable child without selecting a particular control.
    for (int i = 0; i < 20 && !usableDialogFocus(); ++i)
        QTest::keyClick(window, Qt::Key_Tab);
    QVERIFY2(usableDialogFocus(), "Keyboard focus did not reach a usable appearance control");
    auto *arrows = item("trackShowArrows");
    QVERIFY(arrows && arrows->isVisible());
    const bool originalArrows = arrows->property("checked").toBool();
    for (int i = 0; i < 30 && window->activeFocusItem() != arrows; ++i)
        QTest::keyClick(window, Qt::Key_Tab);
    QCOMPARE(window->activeFocusItem(), arrows);
    QTest::keyClick(window, Qt::Key_Space);
    QTRY_COMPARE(arrows->property("checked").toBool(), !originalArrows);

    auto *lineStyle = item("trackLineStyle");
    QVERIFY(lineStyle && lineStyle->isVisible());
    auto *accessibleLineStyle = QAccessible::queryAccessibleInterface(lineStyle);
    QVERIFY(accessibleLineStyle);
    QCOMPARE(accessibleLineStyle->role(), QAccessible::ComboBox);
    QCOMPARE(accessibleLineStyle->text(QAccessible::Name), QStringLiteral("Track line style"));
    lineStyle->forceActiveFocus();
    QTRY_COMPARE(window->activeFocusItem(), lineStyle);
    QTest::keyClick(window, Qt::Key_Space);
    QTest::keyClick(window, Qt::Key_Down);
    QTest::keyClick(window, Qt::Key_Return);
    QTRY_COMPARE(lineStyle->property("currentValue").toString(), QStringLiteral("dashed"));
    lineStyle->forceActiveFocus();
    QTest::keyClick(window, Qt::Key_Space);
    QTest::keyClick(window, Qt::Key_Up);
    QTest::keyClick(window, Qt::Key_Return);
    QTRY_COMPARE(lineStyle->property("currentValue").toString(), QStringLiteral("solid"));
    lineStyle->forceActiveFocus();
    QTest::keyClick(window, Qt::Key_Space);
    QTest::keyClick(window, Qt::Key_Down);
    QTest::keyClick(window, Qt::Key_Return);
    QTRY_COMPARE(lineStyle->property("currentValue").toString(), QStringLiteral("dashed"));

    auto *visualization = item("track3dVisualization");
    QVERIFY(visualization && visualization->isVisible());
    visualization->forceActiveFocus();
    QTRY_COMPARE(window->activeFocusItem(), visualization);
    QTest::keyClick(window, Qt::Key_Space);
    QTest::keyClick(window, Qt::Key_Down);
    QTest::keyClick(window, Qt::Key_Return);
    QTRY_COMPARE(visualization->property("currentValue").toString(), QStringLiteral("altitude"));
    for (const auto &entry : {qMakePair("track3dVisualization", "Track 3D visualization"),
                              qMakePair("track3dLine", "Track 3D line position"),
                              qMakePair("track3dWall", "Track 3D wall color")}) {
        auto *control = item(entry.first);
        QVERIFY(control && control->isVisible());
        auto *accessible = QAccessible::queryAccessibleInterface(control);
        QVERIFY(accessible);
        QCOMPARE(accessible->role(), QAccessible::ComboBox);
        QCOMPARE(accessible->text(QAccessible::Name), QString::fromLatin1(entry.second));
    }
    auto *linePosition = item("track3dLine");
    linePosition->forceActiveFocus();
    QTRY_COMPARE(window->activeFocusItem(), linePosition);
    QTest::keyClick(window, Qt::Key_Space);
    QTest::keyClick(window, Qt::Key_Down);
    QTest::keyClick(window, Qt::Key_Return);
    QTRY_COMPARE(linePosition->property("currentValue").toString(), QStringLiteral("bottom"));
    saveScreenshot(window, QStringLiteral("phone-individual-track-3d-line-position.png"));

    QTest::keyClick(window, Qt::Key_Escape);
    QTRY_VERIFY(!item("trackAppearanceScroll") || !item("trackAppearanceScroll")->isVisible());
    QTRY_COMPARE(window->activeFocusItem(), appearance);
    QCOMPARE(tracks.appearance(row), original);
    Tracks reopened(path);
    const auto reopenedRow = reopened.rowForFile("route.gpx");
    QVERIFY(reopenedRow >= 0);
    QCOMPARE(reopened.appearance(reopenedRow), original);
}


void MapViewTest::batchTrackAppearanceKeyboardFocusAndCancel()
{
    using namespace MapDownloadFixtures;
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    Tracks tracks(directory.filePath("tracks"));
    QVERIFY(tracks.createFolder({}, "Trips"));
    const auto source = directory.filePath("River.gpx");
    QVERIFY(writeFile(source, waypointGroupGpx));
    QVERIFY(tracks.importGpx(QUrl::fromLocalFile(source)));
    QVERIFY(tracks.importGpx(QUrl::fromLocalFile(source), "Trips"));
    const auto first = tracks.appearance(tracks.rowForFile("River.gpx"));
    const auto second = tracks.appearance(tracks.rowForFile("Trips/River.gpx"));
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{"width", 390}, {"height", 720},
                                          {"tracks", QVariant::fromValue(&tracks)}},
                                  MainWindowReady::ActiveMaximized);
    QVERIFY(window);
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    map->restoreMaps({QUrl::fromLocalFile(QStringLiteral(OSMLIN_TEST_MAP))}, {0, 0}, 16);
    QTRY_VERIFY(map->mapAvailable());
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    const auto trigger = [window](const char *name) {
        auto *action = window->findChild<QObject *>(QString::fromLatin1(name));
        return action && QMetaObject::invokeMethod(action, "trigger");
    };
    auto *touch = QTest::createTouchDevice();
    const auto tap = [window, touch](const QPoint &position) {
        QTest::touchEvent(window, touch).press(0, position, window);
        QTest::touchEvent(window, touch).release(0, position, window);
    };
    QVERIFY(trigger("tracksAction"));
    waitForLayers(window);
    QVERIFY(trigger("selectTracksAction"));
    QTRY_VERIFY(item("selectAllTracks") && item("selectAllTracks")->isVisible());
    window->grabWindow();
    QTRY_VERIFY(item("selectAllTracks") && item("selectAllTracks")->isVisible()
                && item("selectAllTracks")->isEnabled());
    tap(sceneCenter(item("selectAllTracks")));
    QTRY_COMPARE(item("tracksPage") ? item("tracksPage")->property("selectionCount").toInt() : -1, 2);
    QTRY_VERIFY(item("selectedTracksOptions") && item("selectedTracksOptions")->isVisible()
                && item("selectedTracksOptions")->isEnabled());
    tap(sceneCenter(item("selectedTracksOptions")));
    QTRY_VERIFY(item("setSelectedTrackAppearance") && item("setSelectedTrackAppearance")->isVisible());
    auto *openAppearance = item("setSelectedTrackAppearance");
    openAppearance->forceActiveFocus(Qt::TabFocusReason);
    QTRY_VERIFY(openAppearance->hasActiveFocus());
    QTest::keyClick(window, Qt::Key_Space);
    QTRY_VERIFY(item("batchTrackAppearanceScroll") && item("batchTrackAppearanceScroll")->isVisible());
    auto *coloring = item("batchTrackColoring");
    QVERIFY(coloring && coloring->isVisible());
    for (int i = 0; i < 30 && window->activeFocusItem() != coloring; ++i)
        QTest::keyClick(window, Qt::Key_Tab);
    QCOMPARE(window->activeFocusItem(), coloring);
    QCOMPARE(coloring->property("currentIndex").toInt(), 0);
    QTest::keyClick(window, Qt::Key_Space);
    QTest::keyClick(window, Qt::Key_Down);
    QTest::keyClick(window, Qt::Key_Return);
    QTRY_COMPARE(coloring->property("currentIndex").toInt(), 1);
    QTest::keyClick(window, Qt::Key_Escape);
    QTRY_VERIFY(!item("batchTrackAppearanceScroll") || !item("batchTrackAppearanceScroll")->isVisible());
    QTRY_VERIFY(item("selectedTracksOptions") && item("selectedTracksOptions")->hasActiveFocus());
    QCOMPARE(tracks.appearance(tracks.rowForFile("River.gpx")), first);
    QCOMPARE(tracks.appearance(tracks.rowForFile("Trips/River.gpx")), second);
    Tracks reopened(directory.filePath("tracks"));
    QCOMPARE(reopened.appearance(reopened.rowForFile("River.gpx")), first);
    QCOMPARE(reopened.appearance(reopened.rowForFile("Trips/River.gpx")), second);
}
