#include "appearance/OpenTrackAppearance.h"
#include "MapViewTest.h"
#include "mapview/TestSupport.h"
#include "mapview/MainWindow.h"
#include "appearance/TrackRenderingWindow.h"
#include "map/MapView.h"
#include "tracks/Tracks.h"
#include "fixtures/MapDownloadFixtures.h"

#include <QAccessible>
#include <QByteArray>
#include <QColor>
#include <QDir>
#include <QFile>
#include <QQmlApplicationEngine>
#include <QQmlComponent>
#include <QQuickItem>
#include <QQuickWindow>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QUrl>
#include <QtTest>

using namespace MapViewTestSupport;

void MapViewTest::rendersRaisedTrackAndRestoresFlatLine()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QByteArray gpx = "<gpx version=\"1.1\"><trk><trkseg>"
        "<trkpt lat=\"56.925\" lon=\"24.157\"/>"
        "<trkpt lat=\"56.927\" lon=\"24.162\"/>"
        "</trkseg></trk></gpx>";
    QVERIFY(MapDownloadFixtures::writeFile(directory.filePath("wall.gpx"), gpx));
    Tracks tracks(directory.path());
    const int row = tracks.rowForFile("wall.gpx");
    QVERIFY(row >= 0);
    QVERIFY(tracks.setShown(row, true));
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("width"), 390}, {QStringLiteral("height"), 800},
                                           {QStringLiteral("tracks"), QVariant::fromValue(&tracks)}});
    QVERIFY(window);
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    map->restoreMaps({QUrl::fromLocalFile(QStringLiteral(OSMLIN_TEST_MAP))}, {24.1595, 56.926}, 16);
    map->restoreTilt(45, 45);
    QTRY_COMPARE(map->zoom(), 16);
    QTRY_VERIFY(hasMapDetail(mapImage(window)));
    QTest::qWait(1000);
    const auto redPixels = [&] {
        const auto image = mapImage(window);
        int count = 0;
        for (int y = 0; y < image.height(); ++y)
            for (int x = 0; x < image.width(); ++x) {
                const QColor color(image.pixel(x, y));
                if (color.red() > 200 && color.green() < 60 && color.blue() < 60)
                    ++count;
            }
        return count;
    };
    const auto flatRed = redPixels();
    QVERIFY(tracks.setBatchAppearance({"wall.gpx"}, {{"visualization", "fixed_height"},
        {"fixedHeight", 500.0}, {"wallColor", "solid"}, {"linePosition", "top_bottom"},
        {"color", "#ff0000"}}));
    QTRY_VERIFY_WITH_TIMEOUT(redPixels() > flatRed + 1000, 10000);
    QVERIFY(tracks.setBatchAppearance({"wall.gpx"}, {{"visualization", ""}}));
    QTRY_VERIFY_WITH_TIMEOUT(redPixels() < flatRed + 1000, 10000);
}

void MapViewTest::elevationGradientPersistence()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QByteArray gpx = "<gpx version=\"1.1\"><trk><trkseg>"
        "<trkpt lat=\"56\" lon=\"24\"><ele>-10</ele></trkpt>"
        "<trkpt lat=\"56\" lon=\"24.001\"/>"
        "<trkpt lat=\"56\" lon=\"24.002\"><ele>15</ele></trkpt>"
        "<trkpt lat=\"56\" lon=\"24.003\"><ele>40</ele></trkpt>"
        "</trkseg><trkseg><trkpt lat=\"57\" lon=\"24\"/>"
        "<trkpt lat=\"57\" lon=\"24.001\"/></trkseg></trk></gpx>";
    QVERIFY(MapDownloadFixtures::writeFile(directory.filePath("elevation.gpx"), gpx));
    Tracks tracks(directory.path());
    const int row = tracks.rowForFile("elevation.gpx");
    QVERIFY(row >= 0);
    QVERIFY(tracks.setShown(row, true));
    QVERIFY(tracks.setGradientAppearance(row, {}, {}, "elevation"));
    const auto segments = tracks.visibleSegments();
    QCOMPARE(segments.size(), 2);
    QCOMPARE(segments[0].colors, (QList<quint32>{0xff5adc5f, 0xffc8c8c8, 0xffd4ef32, 0xfff3374d}));
    QCOMPARE(segments[1].colors, (QList<quint32>{0xffc8c8c8, 0xffc8c8c8}));
    Tracks reopened(directory.path());
    const int restored = reopened.rowForFile("elevation.gpx");
    QCOMPARE(reopened.appearance(restored).value("coloring").toString(), QStringLiteral("elevation"));
    const auto restoredSegments = reopened.visibleSegments();
    QVERIFY(!restoredSegments.isEmpty());
    QCOMPARE(restoredSegments[0].colors, segments[0].colors);
    QVERIFY(QDir().mkpath(directory.filePath("palette-data/color-palette")));
    QVERIFY(QDir().mkpath(directory.filePath("palette-data/tracks")));
    QVERIFY(MapDownloadFixtures::writeFile(directory.filePath("palette-data/color-palette/route_elevation_test.txt"),
                                           "0,0,0,255\n1,255,0,0\n"));
    QVERIFY(MapDownloadFixtures::writeFile(directory.filePath("palette-data/tracks/elevation.gpx"), gpx));
    Tracks paletteTracks(directory.filePath("palette-data/tracks"));
    QVERIFY(paletteTracks.setGradientAppearance(0, {}, {}, "elevation"));
    QVERIFY(paletteTracks.setBatchAppearance({"elevation.gpx"}, {{"gradientPalette", "test"}}));
    const auto paletteSegments = paletteTracks.visibleSegments();
    QVERIFY(!paletteSegments.isEmpty());
    QVERIFY(!paletteSegments[0].colors.isEmpty());
    QCOMPARE(paletteSegments[0].colors.first(), quint32(0xff0000ff));
    QCOMPARE(paletteSegments[0].colors.last(), quint32(0xffff0000));
    QCOMPARE(Tracks(directory.filePath("palette-data/tracks")).appearance(0).value("gradientPalette").toString(), QStringLiteral("test"));
    QVERIFY(MapDownloadFixtures::writeFile(directory.filePath("palette-data/tracks/second.gpx"), gpx));
    QVERIFY(MapDownloadFixtures::writeFile(directory.filePath("palette-data/tracks/unselected.gpx"), gpx));
    Tracks batch(directory.filePath("palette-data/tracks"));
    QVERIFY(batch.setBatchAppearance({"elevation.gpx"}, {{"width", "bold"}, {"gradientPalette", "old"}}));
    QVERIFY(batch.setBatchAppearance({"second.gpx"}, {{"width", "thin"}, {"gradientPalette", "other"}}));
    QVERIFY(batch.setBatchAppearance({"unselected.gpx"}, {{"gradientPalette", "untouched"}}));
    const auto untouched = batch.appearance(batch.rowForFile("unselected.gpx"));
    QFile original(directory.filePath("palette-data/tracks/second.gpx"));
    QVERIFY(original.open(QIODevice::ReadOnly));
    const auto originalBytes = original.readAll();
    original.close();
    QVERIFY(batch.setBatchAppearance({"elevation.gpx", "second.gpx"}, {{"gradientPalette", "test"}}));
    Tracks batchReopened(directory.filePath("palette-data/tracks"));
    QCOMPARE(batchReopened.appearance(batchReopened.rowForFile("elevation.gpx")).value("width").toString(), QStringLiteral("bold"));
    QCOMPARE(batchReopened.appearance(batchReopened.rowForFile("second.gpx")).value("width").toString(), QStringLiteral("thin"));
    for (const auto &name : {QStringLiteral("elevation.gpx"), QStringLiteral("second.gpx")})
        QCOMPARE(batchReopened.appearance(batchReopened.rowForFile(name)).value("gradientPalette").toString(), QStringLiteral("test"));
    QCOMPARE(batchReopened.appearance(batchReopened.rowForFile("unselected.gpx")), untouched);
    QVERIFY(original.open(QIODevice::ReadOnly));
    QCOMPARE(original.readAll(), originalBytes);
    QVERIFY(reopened.setBatchAppearance({"elevation.gpx"}, {{"coloring", "elevation"}}));
    QFile file(directory.filePath("elevation.gpx"));
    QVERIFY(file.open(QIODevice::ReadOnly));
    QCOMPARE(file.readAll(), gpx);
    const QByteArray flat = "<gpx version=\"1.1\"><trk><trkseg>"
        "<trkpt lat=\"56\" lon=\"24\"><ele>100</ele></trkpt>"
        "<trkpt lat=\"56\" lon=\"24.001\"><ele>125</ele></trkpt>"
        "</trkseg></trk></gpx>";
    QVERIFY(MapDownloadFixtures::writeFile(directory.filePath("flat.gpx"), flat));
    Tracks flatTracks(directory.path());
    const int flatRow = flatTracks.rowForFile("flat.gpx");
    QVERIFY(flatRow >= 0);
    QVERIFY(flatTracks.setShown(flatRow, true));
    QVERIFY(flatTracks.setGradientAppearance(flatRow, {}, {}, "elevation"));
    bool foundFlat = false;
    for (const auto &segment : flatTracks.visibleSegments()) {
        if (segment.points.size() == 2 && !segment.elevations.isEmpty()
            && segment.points.first().x() == 24 && segment.elevations.first() == 100) {
            QVERIFY(!segment.colors.isEmpty());
            QCOMPARE(segment.colors.last(), quint32(0xffd4ef32));
            foundFlat = true;
        }
    }
    QVERIFY(foundFlat);
}








void MapViewTest::retainsTrack3dLinePositionWithTouch()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto path = directory.filePath("tracks");
    QVERIFY(QDir().mkpath(path));
    const QByteArray gpx = R"(<gpx version="1.1" creator="test" xmlns="http://www.topografix.com/GPX/1/1"><trk><trkseg><trkpt lat="0" lon="0"><ele>10</ele></trkpt><trkpt lat="0" lon="0.001"><ele>20</ele></trkpt></trkseg></trk></gpx>)";
    QVERIFY(MapDownloadFixtures::writeFile(QDir(path).filePath("route.gpx"), gpx));
    Tracks tracks(path);
    const int row = tracks.rowForFile("route.gpx");
    QVERIFY(row >= 0);
    QVERIFY(tracks.setShown(row, true));
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("width"), 390}, {QStringLiteral("height"), 800},
                                           {QStringLiteral("tracks"), QVariant::fromValue(&tracks)}},
                                  MainWindowReady::ActiveMaximized);
    QVERIFY(window);
    auto *action = window->findChild<QObject *>(QStringLiteral("tracksAction"));
    QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
    auto *touch = QTest::createTouchDevice();
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    const auto tap = [&](QQuickItem *control) {
        if (!control || !control->isVisible())
            return false;
        const auto point = sceneCenter(control);
        if (!window->contentItem()->contains(point))
            return false;
        QTest::touchEvent(window, touch).press(0, point, window);
        QTest::touchEvent(window, touch).release(0, point, window);
        return true;
    };
    QTRY_VERIFY(item("trackEntry") && item("trackEntry")->isVisible());
    QVERIFY(layersReady(window));
    QVERIFY(tap(item("trackEntry")));
    QTRY_VERIFY(item("trackAppearance") && item("trackAppearance")->isVisible());
    QVERIFY(layersReady(window));
    QVERIFY(tap(item("trackAppearance")));
    QTRY_VERIFY(item("trackAppearanceScroll") && item("trackAppearanceScroll")->isVisible());
    auto *scroll = item("trackAppearanceScroll");
    auto *flick = scroll->property("contentItem").value<QQuickItem *>();
    QVERIFY(flick);
    const auto reveal = [&](QQuickItem *control) {
        if (!control)
            return false;
        for (int attempt = 0; attempt < 5; ++attempt) {
            if (control->isVisible() && scroll->contains(scroll->mapFromScene(sceneCenter(control))))
                return true;
            const bool above = scroll->mapFromScene(sceneCenter(control)).y() < 0;
            const auto start = scroll->mapToScene({scroll->width() - 45, above ? 35.0 : scroll->height() - 35}).toPoint();
            const auto end = scroll->mapToScene({scroll->width() - 45, above ? scroll->height() - 35 : 35.0}).toPoint();
            if (!window->contentItem()->contains(start) || !window->contentItem()->contains(end))
                return false;
            QTest::touchEvent(window, touch).press(0, start, window);
            QTest::touchEvent(window, touch).move(0, end, window);
            QTest::touchEvent(window, touch).release(0, end, window);
            if (!QTest::qWaitFor([&] { return !flick->property("moving").toBool(); }, 5000))
                return false;
        }
        return control->isVisible() && scroll->contains(scroll->mapFromScene(sceneCenter(control)));
    };
    auto *visualization = item("track3dVisualization");
    QVERIFY(visualization);
    QVERIFY(reveal(visualization));
    QVERIFY(tap(visualization));
    QTRY_VERIFY(item("track3dVisualization-altitude") && item("track3dVisualization-altitude")->isVisible());
    QVERIFY(tap(item("track3dVisualization-altitude")));
    QTRY_COMPARE(visualization->property("currentValue").toString(), QStringLiteral("altitude"));
    for (const auto &entry : {qMakePair("track3dHeight", "Wall height in meters"),
                              qMakePair("track3dScale", "Vertical exaggeration in tenths")}) {
        auto *control = item(entry.first);
        QVERIFY(control);
        auto *accessible = QAccessible::queryAccessibleInterface(control);
        QVERIFY(accessible);
        QCOMPARE(accessible->role(), QAccessible::SpinBox);
        QCOMPARE(accessible->text(QAccessible::Name), QString::fromLatin1(entry.second));
    }
    auto *line = item("track3dLine");
    QTRY_VERIFY(line && line->isVisible());
    QVERIFY(reveal(line));
    auto *popup = line->property("popup").value<QObject *>();
    QVERIFY(popup);
    QVERIFY(tap(line));
    QTRY_VERIFY(popup->property("visible").toBool());
    auto *choices = popup->property("contentItem").value<QQuickItem *>();
    QVERIFY(choices);
    QQuickItem *bottom = nullptr;
    QTRY_VERIFY(QMetaObject::invokeMethod(choices, "itemAtIndex", Q_RETURN_ARG(QQuickItem *, bottom), Q_ARG(int, 1)) && bottom);
    QCOMPARE(bottom->property("text").toString(), QStringLiteral("Line: Bottom"));
    QTRY_VERIFY(bottom->isVisible() && choices->contains(choices->mapFromScene(sceneCenter(bottom))));
    QVERIFY(tap(bottom));
    QTRY_COMPARE(line->property("currentValue").toString(), QStringLiteral("bottom"));
    QVERIFY(reveal(visualization));
    QVERIFY(tap(visualization));
    QTRY_VERIFY(item("track3dVisualization-") && item("track3dVisualization-")->isVisible());
    QVERIFY(tap(item("track3dVisualization-")));
    QTRY_COMPARE(visualization->property("currentValue").toString(), QString());
    QTRY_VERIFY(!line->isVisible());
    QCOMPARE(line->property("currentValue").toString(), QStringLiteral("bottom"));
    QVERIFY(tap(visualization));
    QTRY_VERIFY(item("track3dVisualization-altitude") && item("track3dVisualization-altitude")->isVisible());
    QVERIFY(tap(item("track3dVisualization-altitude")));
    QTRY_COMPARE(visualization->property("currentValue").toString(), QStringLiteral("altitude"));
    QTRY_VERIFY(line->isVisible());
    QCOMPARE(line->property("currentValue").toString(), QStringLiteral("bottom"));
    QVERIFY(reveal(line));
    saveScreenshot(window, QStringLiteral("phone-track-3d-bottom-retained.png"));
    auto *save = item("saveTrackAppearance");
    QVERIFY(save);
    QVERIFY(reveal(save));
    QVERIFY(tap(save));
    QTRY_COMPARE(tracks.appearance(row).value("visualization").toString(), QStringLiteral("altitude"));
    QTRY_COMPARE(tracks.appearance(row).value("linePosition").toString(), QStringLiteral("bottom"));
    Tracks reopened(path);
    const int reopenedRow = reopened.rowForFile("route.gpx");
    QVERIFY(reopenedRow >= 0);
    QCOMPARE(reopened.appearance(reopenedRow).value("visualization").toString(), QStringLiteral("altitude"));
    QCOMPARE(reopened.appearance(reopenedRow).value("linePosition").toString(), QStringLiteral("bottom"));
    QVERIFY(tap(item("trackAppearance")));
    QTRY_VERIFY(scroll->isVisible());
    QVERIFY(reveal(visualization));
    QVERIFY(tap(visualization));
    QTRY_VERIFY(item("track3dVisualization-") && item("track3dVisualization-")->isVisible());
    QVERIFY(tap(item("track3dVisualization-")));
    QTRY_COMPARE(visualization->property("currentValue").toString(), QString());
    QTRY_VERIFY(!line->isVisible());
    QVERIFY(reveal(save));
    QVERIFY(tap(save));
    QTRY_COMPARE(tracks.appearance(row).value("visualization").toString(), QString());
    QCOMPARE(tracks.appearance(row).value("linePosition").toString(), QStringLiteral("bottom"));
    Tracks inactive(path);
    const int inactiveRow = inactive.rowForFile("route.gpx");
    QVERIFY(inactiveRow >= 0);
    QCOMPARE(inactive.appearance(inactiveRow).value("visualization").toString(), QString());
    QCOMPARE(inactive.appearance(inactiveRow).value("linePosition").toString(), QStringLiteral("bottom"));
    QVERIFY(tap(item("trackAppearance")));
    QTRY_VERIFY(scroll->isVisible());
    QVERIFY(reveal(visualization));
    QVERIFY(tap(visualization));
    QTRY_VERIFY(item("track3dVisualization-altitude") && item("track3dVisualization-altitude")->isVisible());
    QVERIFY(tap(item("track3dVisualization-altitude")));
    QTRY_VERIFY(line->isVisible());
    QCOMPARE(line->property("currentValue").toString(), QStringLiteral("bottom"));
}


static void staleTrackConfirmationDoesNotChangeNextTrack(bool rename, bool removeBeforeOpen = false)
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QByteArray gpx = R"(<gpx version="1.1" creator="test" xmlns="http://www.topografix.com/GPX/1/1"><trk><trkseg><trkpt lat="0" lon="0"/><trkpt lat="0" lon="0.001"/></trkseg></trk></gpx>)";
    QVERIFY(MapDownloadFixtures::writeFile(directory.filePath("a.gpx"), gpx));
    QVERIFY(MapDownloadFixtures::writeFile(directory.filePath("b.gpx"), gpx));
    Tracks tracks(directory.path());
    QVERIFY(tracks.setBatchAppearance({"b.gpx"}, {{"width", "thin"}}));
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("width"), 390}, {QStringLiteral("height"), 800},
                                           {QStringLiteral("tracks"), QVariant::fromValue(&tracks)}},
                                  MainWindowReady::ActiveMaximized);
    QVERIFY(window);
    auto *touch = QTest::createTouchDevice();
    openTrackAppearance(window, touch, QStringLiteral("a.gpx"));
    if (QTest::currentTestFailed())
        return;
    auto *overview = sceneItem(window->contentItem(), QStringLiteral("trackOverviewPage"));
    QVERIFY(overview);
    QCOMPARE(overview->property("entryIdentity").toString(), tracks.entryIdentity(tracks.rowForFile("a.gpx")));
    QTest::keyClick(window, Qt::Key_Escape);
    if (removeBeforeOpen)
        QVERIFY(tracks.removeTrack(tracks.rowForFile("a.gpx")));
    auto *action = window->findChild<QObject *>(rename ? QStringLiteral("renameTrackAction")
                                                       : QStringLiteral("deleteTrackAction"));
    QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
    auto *button = sceneItem(window->contentItem(), rename ? QStringLiteral("confirmTrackRename")
                                                           : QStringLiteral("confirmTrackDelete"));
    QTRY_VERIFY(button && button->isVisible());
    auto *dialog = window->findChild<QObject *>(rename ? QStringLiteral("renameTrackDialog")
                                                       : QStringLiteral("deleteTrackDialog"));
    QVERIFY(dialog);
    QCOMPARE(dialog->property("entryIdentity").toString(), overview->property("entryIdentity").toString());
    auto *error = sceneItem(window->contentItem(), rename ? QStringLiteral("renameTrackError")
                                                         : QStringLiteral("deleteTrackError"));
    QVERIFY(error);
    QVERIFY(tracks.error().isEmpty());
    QVERIFY(!error->isVisible());
    if (rename) {
        auto *name = sceneItem(window->contentItem(), QStringLiteral("newTrackName"));
        QVERIFY(name);
        name->setProperty("text", QStringLiteral("changed"));
    }
    if (!removeBeforeOpen) {
        QCOMPARE(tracks.rowForFile("a.gpx"), 0);
        QVERIFY(tracks.removeTrack(0));
    }
    QCOMPARE(tracks.rowForFile("b.gpx"), 0);
    const auto appearance = tracks.appearance(0);
    QFile settings(directory.filePath("selection.ini"));
    QVERIFY(settings.open(QIODevice::ReadOnly));
    const auto settingsBefore = settings.readAll();
    settings.close();
    QFile survivor(directory.filePath("b.gpx"));
    QVERIFY(survivor.open(QIODevice::ReadOnly));
    const auto bytesBefore = survivor.readAll();
    survivor.close();
    QVERIFY(CheckedTouch::tapControl(window, touch, button));
    const auto unavailable = QStringLiteral("The saved GPX track is no longer available.");
    QTRY_COMPARE(tracks.error(), unavailable);
    QTRY_VERIFY(error->isVisible());
    QCOMPARE(error->property("text").toString(), unavailable);
    QVERIFY(dialog->property("visible").toBool());
    QCOMPARE(tracks.rowForFile("b.gpx"), 0);
    QCOMPARE(tracks.appearance(0), appearance);
    QVERIFY(settings.open(QIODevice::ReadOnly));
    QCOMPARE(settings.readAll(), settingsBefore);
    settings.close();
    QVERIFY(survivor.open(QIODevice::ReadOnly));
    QCOMPARE(survivor.readAll(), bytesBefore);
    survivor.close();
    QVERIFY(!QFile::exists(directory.filePath("changed.gpx")));
    Tracks reopened(directory.path());
    QCOMPARE(reopened.appearance(reopened.rowForFile("b.gpx")), appearance);
}

void MapViewTest::staleTrackRenameDoesNotChangeNextTrack()
{
    staleTrackConfirmationDoesNotChangeNextTrack(true);
}

void MapViewTest::staleTrackDeleteDoesNotChangeNextTrack()
{
    staleTrackConfirmationDoesNotChangeNextTrack(false);
}

void MapViewTest::staleTrackBeforeDialogDoesNotChangeNextTrack()
{
    staleTrackConfirmationDoesNotChangeNextTrack(true, true);
    if (!QTest::currentTestFailed())
        staleTrackConfirmationDoesNotChangeNextTrack(false, true);
}

void MapViewTest::staleTrackDoesNotDismissPlacePanel()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QByteArray gpx = R"(<gpx version="1.1" creator="test" xmlns="http://www.topografix.com/GPX/1/1"><trk><trkseg><trkpt lat="0" lon="0"/><trkpt lat="0" lon="0.001"/></trkseg></trk></gpx>)";
    QVERIFY(MapDownloadFixtures::writeFile(directory.filePath("a.gpx"), gpx));
    QVERIFY(MapDownloadFixtures::writeFile(directory.filePath("b.gpx"), gpx));
    Tracks tracks(directory.path());
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("width"), 390}, {QStringLiteral("height"), 800},
                                           {QStringLiteral("tracks"), QVariant::fromValue(&tracks)}},
                                  MainWindowReady::ActiveMaximized);
    QVERIFY(window);
    auto *touch = QTest::createTouchDevice();
    openTrackAppearance(window, touch, QStringLiteral("a.gpx"));
    if (QTest::currentTestFailed())
        return;
    QTest::keyClick(window, Qt::Key_Escape);
    auto *overview = sceneItem(window->contentItem(), QStringLiteral("trackOverviewPage"));
    auto *panel = sceneItem(window->contentItem(), QStringLiteral("placePanel"));
    QVERIFY(overview && panel);
    QCOMPARE(overview->property("entryIdentity").toString(), tracks.entryIdentity(tracks.rowForFile("a.gpx")));
    QVERIFY(panel->setProperty("opened", true));
    QVERIFY(tracks.removeTrack(tracks.rowForFile("a.gpx")));
    QVERIFY(QMetaObject::invokeMethod(overview, "showOnMap"));
    QVERIFY(panel->property("opened").toBool());
    QCOMPARE(tracks.rowForFile("b.gpx"), 0);
}

void MapViewTest::trackRemovedDuringPlaceDismissalDoesNotShowNextTrack()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QByteArray gpx = R"(<gpx version="1.1" creator="test" xmlns="http://www.topografix.com/GPX/1/1"><trk><trkseg><trkpt lat="0" lon="0"/><trkpt lat="0" lon="0.001"/></trkseg></trk></gpx>)";
    QVERIFY(MapDownloadFixtures::writeFile(directory.filePath("a.gpx"), gpx));
    QVERIFY(MapDownloadFixtures::writeFile(directory.filePath("b.gpx"), gpx));
    Tracks tracks(directory.path());
    tracks.setShown(tracks.rowForFile("b.gpx"), false);
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("width"), 390}, {QStringLiteral("height"), 800},
                                           {QStringLiteral("tracks"), QVariant::fromValue(&tracks)}},
                                  MainWindowReady::ActiveMaximized);
    QVERIFY(window);
    auto *touch = QTest::createTouchDevice();
    openTrackAppearance(window, touch, QStringLiteral("a.gpx"));
    if (QTest::currentTestFailed())
        return;
    QTest::keyClick(window, Qt::Key_Escape);
    auto *overview = sceneItem(window->contentItem(), QStringLiteral("trackOverviewPage"));
    auto *panel = sceneItem(window->contentItem(), QStringLiteral("placePanel"));
    QVERIFY(overview && panel);
    QCOMPARE(overview->property("entryIdentity").toString(), tracks.entryIdentity(tracks.rowForFile("a.gpx")));
    QQmlComponent observer(&engine);
    observer.setData(R"(
        import QtQuick
        QtObject {
            required property var panel
            required property var tracks
            property bool fired: false
            property Connections connection: Connections {
                target: panel
                function onClosed() {
                    fired = true
                    tracks.removeTrack(tracks.rowForFile("a.gpx"))
                }
            }
        }
    )", QUrl());
    QScopedPointer<QObject> connection(observer.createWithInitialProperties({
        {QStringLiteral("panel"), QVariant::fromValue(panel)},
        {QStringLiteral("tracks"), QVariant::fromValue(&tracks)}}));
    QVERIFY2(connection, qPrintable(observer.errorString()));
    QVERIFY(panel->setProperty("opened", true));
    QVERIFY(QMetaObject::invokeMethod(overview, "showOnMap"));
    QVERIFY(connection->property("fired").toBool());
    QCOMPARE(tracks.rowForFile("a.gpx"), -1);
    QCOMPARE(tracks.rowForFile("b.gpx"), 0);
    QVERIFY(!tracks.isShown(0));
    QVERIFY(!panel->property("opened").toBool());
    QVERIFY(sceneItem(window->contentItem(), QStringLiteral("trackOverviewPage")));
}

void MapViewTest::trackOverviewClosedDuringPlaceDismissal()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QByteArray gpx = R"(<gpx version="1.1" creator="test" xmlns="http://www.topografix.com/GPX/1/1"><trk><trkseg><trkpt lat="0" lon="0"/><trkpt lat="0" lon="0.001"/></trkseg></trk></gpx>)";
    QVERIFY(MapDownloadFixtures::writeFile(directory.filePath("a.gpx"), gpx));
    Tracks tracks(directory.path());
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("width"), 390}, {QStringLiteral("height"), 800},
                                           {QStringLiteral("tracks"), QVariant::fromValue(&tracks)}},
                                  MainWindowReady::ActiveMaximized);
    QVERIFY(window);
    auto *touch = QTest::createTouchDevice();
    openTrackAppearance(window, touch, QStringLiteral("a.gpx"));
    if (QTest::currentTestFailed())
        return;
    QTest::keyClick(window, Qt::Key_Escape);
    auto *overview = sceneItem(window->contentItem(), QStringLiteral("trackOverviewPage"));
    auto *panel = sceneItem(window->contentItem(), QStringLiteral("placePanel"));
    QVERIFY(overview && panel);
    tracks.setShown(tracks.rowForFile("a.gpx"), false);
    QVERIFY(!tracks.isShown(tracks.rowForFile("a.gpx")));
    QQmlComponent observer(&engine);
    observer.setData(R"(
        import QtQuick
        QtObject {
            required property var panel
            required property var overview
            required property var window
            property bool fired: false
            property bool removed: false
            property Connections connection: Connections {
                target: panel
                function onClosed() {
                    fired = true
                    overview.closeRequested()
                    removed = window.pageStack.layers.currentItem !== overview
                }
            }
        }
    )", QUrl());
    QScopedPointer<QObject> connection(observer.createWithInitialProperties({
        {QStringLiteral("panel"), QVariant::fromValue(panel)},
        {QStringLiteral("overview"), QVariant::fromValue(overview)},
        {QStringLiteral("window"), QVariant::fromValue(window)}}));
    QVERIFY2(connection, qPrintable(observer.errorString()));
    QVERIFY(panel->setProperty("opened", true));
    QVERIFY(QMetaObject::invokeMethod(overview, "showOnMap"));
    QVERIFY(connection->property("fired").toBool());
    QVERIFY(connection->property("removed").toBool());
    QVERIFY(!tracks.isShown(tracks.rowForFile("a.gpx")));
}

static void staleTrackAppearanceDoesNotChangeNextTrack()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QByteArray gpx = R"(<gpx version="1.1" creator="test" xmlns="http://www.topografix.com/GPX/1/1"><trk><trkseg><trkpt lat="0" lon="0"/><trkpt lat="0" lon="0.001"/></trkseg></trk></gpx>)";
    QVERIFY(MapDownloadFixtures::writeFile(directory.filePath("a.gpx"), gpx));
    QVERIFY(MapDownloadFixtures::writeFile(directory.filePath("b.gpx"), gpx));
    Tracks tracks(directory.path());
    QCOMPARE(tracks.rowForFile("a.gpx"), 0);
    QCOMPARE(tracks.rowForFile("b.gpx"), 1);
    QVERIFY(tracks.setBatchAppearance({"a.gpx"}, {{"width", "bold"}, {"showArrows", true}}));
    QVERIFY(tracks.setBatchAppearance({"b.gpx"}, {{"width", "thin"}, {"showArrows", false}}));
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("width"), 390}, {QStringLiteral("height"), 800},
                                           {QStringLiteral("tracks"), QVariant::fromValue(&tracks)}},
                                  MainWindowReady::ActiveMaximized);
    QVERIFY(window);
    auto *touch = QTest::createTouchDevice();
    openTrackAppearance(window, touch, QStringLiteral("a.gpx"));
    if (QTest::currentTestFailed())
        return;
    auto *page = sceneItem(window->contentItem(), QStringLiteral("trackOverviewPage"));
    QVERIFY(page);
    QCOMPARE(page->property("trackRow").toInt(), 0);
    const auto untouchedB = tracks.appearance(1);
    QCOMPARE(tracks.appearance(0).value("showArrows").toBool(), true);
    QVERIFY(tracks.addWaypoint("a.gpx", QPointF(0.0005, 0), "point", {}, {}));
    auto *arrows = sceneItem(window->contentItem(), QStringLiteral("trackShowArrows"));
    QVERIFY(arrows);
    QVERIFY(CheckedTouch::tapControl(window, touch, arrows));
    auto *scroll = sceneItem(window->contentItem(), QStringLiteral("trackAppearanceScroll"));
    QVERIFY(scroll);
    auto *flick = scroll->property("contentItem").value<QQuickItem *>();
    QVERIFY(flick);
    flick->setProperty("contentY", flick->property("contentHeight").toReal() - flick->height());
    auto *save = sceneItem(window->contentItem(), QStringLiteral("saveTrackAppearance"));
    QTRY_VERIFY(save && save->isVisible());
    QVERIFY(CheckedTouch::tapControl(window, touch, save));
    QTRY_VERIFY(!scroll->isVisible());
    QCOMPARE(tracks.appearance(0).value("width").toString(), QStringLiteral("bold"));
    QCOMPARE(tracks.appearance(0).value("showArrows").toBool(), false);
    QCOMPARE(tracks.appearance(1), untouchedB);
    Tracks reopenedAfterEdit(directory.path());
    QCOMPARE(reopenedAfterEdit.appearance(reopenedAfterEdit.rowForFile("a.gpx"))
                 .value("showArrows").toBool(), false);
    auto *open = sceneItem(window->contentItem(), QStringLiteral("trackAppearance"));
    QVERIFY(CheckedTouch::tapControl(window, touch, open));
    QTRY_VERIFY(scroll->isVisible());
    QCOMPARE(tracks.appearance(0).value("showArrows").toBool(), false);
    QVERIFY(CheckedTouch::tapControl(window, touch, arrows));
    QVERIFY(tracks.removeTrack(0));
    QCOMPARE(tracks.rowForFile("b.gpx"), 0);
    const auto appearance = tracks.appearance(0);
    QFile settings(directory.filePath("selection.ini"));
    QVERIFY(settings.open(QIODevice::ReadOnly));
    const auto settingsAfterDeletion = settings.readAll();
    settings.close();
    QFile survivor(directory.filePath("b.gpx"));
    QVERIFY(survivor.open(QIODevice::ReadOnly));
    const auto bytes = survivor.readAll();
    survivor.close();
    flick->setProperty("contentY", flick->property("contentHeight").toReal() - flick->height());
    QTRY_VERIFY(save && save->isVisible());
    QVERIFY(CheckedTouch::tapControl(window, touch, save));
    QCOMPARE(tracks.appearance(0), appearance);
    QVERIFY(settings.open(QIODevice::ReadOnly));
    QCOMPARE(settings.readAll(), settingsAfterDeletion);
    settings.close();
    QVERIFY(survivor.open(QIODevice::ReadOnly));
    QCOMPARE(survivor.readAll(), bytes);
    survivor.close();
    Tracks reopened(directory.path());
    QCOMPARE(reopened.appearance(reopened.rowForFile("b.gpx")), appearance);

    // A notified same-path download is a new entry, even though its row is unchanged.
    QTest::keyClick(window, Qt::Key_Escape);
    QTRY_VERIFY(!scroll->isVisible());
    QVERIFY(CheckedTouch::tapControl(window, touch, open));
    QTRY_VERIFY(scroll->isVisible());
    QVERIFY(CheckedTouch::tapControl(window, touch, arrows));
    QVERIFY(MapDownloadFixtures::writeFile(directory.filePath("b.gpx"), gpx));
    tracks.refreshDownloadedTrack(QUrl::fromLocalFile(directory.filePath("b.gpx")));
    const auto replacementAppearance = tracks.appearance(tracks.rowForFile("b.gpx"));
    QVERIFY(settings.open(QIODevice::ReadOnly));
    const auto settingsAfterReplacement = settings.readAll();
    settings.close();
    QVERIFY(survivor.open(QIODevice::ReadOnly));
    const auto replacementBytes = survivor.readAll();
    survivor.close();
    flick->setProperty("contentY", flick->property("contentHeight").toReal() - flick->height());
    QTRY_VERIFY(save && save->isVisible());
    QVERIFY(CheckedTouch::tapControl(window, touch, save));
    QCOMPARE(tracks.appearance(tracks.rowForFile("b.gpx")), replacementAppearance);
    QVERIFY(settings.open(QIODevice::ReadOnly));
    QCOMPARE(settings.readAll(), settingsAfterReplacement);
    settings.close();
    QVERIFY(survivor.open(QIODevice::ReadOnly));
    QCOMPARE(survivor.readAll(), replacementBytes);
    survivor.close();
    Tracks reopenedReplacement(directory.path());
    QCOMPARE(reopenedReplacement.appearance(reopenedReplacement.rowForFile("b.gpx")), replacementAppearance);

    // An unannounced external write cannot invalidate an identity the application still owns.
    QTest::keyClick(window, Qt::Key_Escape);
    QTRY_VERIFY(!scroll->isVisible());
    QVERIFY(CheckedTouch::tapControl(window, touch, open));
    QTRY_VERIFY(scroll->isVisible());
    const bool oldArrows = tracks.appearance(0).value("showArrows").toBool();
    QVERIFY(CheckedTouch::tapControl(window, touch, arrows));
    const QByteArray externalGpx = gpx + "\n";
    QVERIFY(MapDownloadFixtures::writeFile(directory.filePath("b.gpx"), externalGpx));
    flick->setProperty("contentY", flick->property("contentHeight").toReal() - flick->height());
    QTRY_VERIFY(save && save->isVisible());
    QVERIFY(CheckedTouch::tapControl(window, touch, save));
    QTRY_VERIFY(!scroll->isVisible());
    QCOMPARE(tracks.appearance(0).value("showArrows").toBool(), !oldArrows);
    QVERIFY(survivor.open(QIODevice::ReadOnly));
    QCOMPARE(survivor.readAll(), externalGpx);
    survivor.close();
    Tracks reopenedExternal(directory.path());
    QCOMPARE(reopenedExternal.appearance(reopenedExternal.rowForFile("b.gpx")), tracks.appearance(0));

    // An unloadable notified replacement also invalidates the open dialog.
    QVERIFY(CheckedTouch::tapControl(window, touch, open));
    QTRY_VERIFY(scroll->isVisible());
    QVERIFY(CheckedTouch::tapControl(window, touch, arrows));
    const auto oldIdentity = tracks.entryIdentity(0);
    QVERIFY(MapDownloadFixtures::writeFile(directory.filePath("b.gpx"), QByteArray("<gpx><broken")));
    tracks.refreshDownloadedTrack(QUrl::fromLocalFile(directory.filePath("b.gpx")));
    QCOMPARE(tracks.rowForIdentity(oldIdentity), -1);
    const auto malformedAppearance = tracks.appearance(0);
    QVERIFY(settings.open(QIODevice::ReadOnly));
    const auto malformedSettings = settings.readAll();
    settings.close();
    flick->setProperty("contentY", flick->property("contentHeight").toReal() - flick->height());
    QTRY_VERIFY(save && save->isVisible());
    QVERIFY(CheckedTouch::tapControl(window, touch, save));
    QCOMPARE(tracks.appearance(0), malformedAppearance);
    QVERIFY(settings.open(QIODevice::ReadOnly));
    QCOMPARE(settings.readAll(), malformedSettings);
    settings.close();
    QVERIFY(survivor.open(QIODevice::ReadOnly));
    QCOMPARE(survivor.readAll(), QByteArray("<gpx><broken"));
}

static void trackIdentityFollowsMovesAndRejectsReplacements()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QByteArray gpx = R"(<gpx version="1.1" creator="test" xmlns="http://www.topografix.com/GPX/1/1"><trk><trkseg><trkpt lat="0" lon="0"/><trkpt lat="0" lon="0.001"/></trkseg></trk></gpx>)";
    QVERIFY(MapDownloadFixtures::writeFile(directory.filePath("a.gpx"), gpx));
    QVERIFY(MapDownloadFixtures::writeFile(directory.filePath("b.gpx"), gpx));
    Tracks tracks(directory.path());
    const auto a = tracks.entryIdentity(tracks.rowForFile("a.gpx"));
    const auto b = tracks.entryIdentity(tracks.rowForFile("b.gpx"));
    QVERIFY(!a.isEmpty() && !b.isEmpty() && a != b);
    QVERIFY(tracks.addWaypoint("a.gpx", QPointF(0.0005, 0), "point", {}, {}));
    QCOMPARE(tracks.rowForIdentity(a), tracks.rowForFile("a.gpx"));
    QCOMPARE(tracks.renameTrack(tracks.rowForIdentity(a), "renamed"), QStringLiteral("renamed"));
    QVERIFY(tracks.createFolder({}, "folder"));
    QVERIFY(tracks.moveTrack("renamed.gpx", "folder"));
    QCOMPARE(tracks.rowForIdentity(a), tracks.rowForFile("folder/renamed.gpx"));
    QVERIFY(tracks.setAppearanceForIdentity(a, {{"width", "bold"}}));
    QVERIFY(MapDownloadFixtures::writeFile(directory.filePath("b.gpx"), gpx));
    tracks.refreshDownloadedTrack(QUrl::fromLocalFile(directory.filePath("b.gpx")));
    QCOMPARE(tracks.rowForIdentity(b), -1);
    QVERIFY(!tracks.setAppearanceForIdentity(b, {{"width", "bold"}}));
    const auto replacement = tracks.entryIdentity(tracks.rowForFile("b.gpx"));
    QVERIFY(!replacement.isEmpty() && replacement != b);
    QVERIFY(MapDownloadFixtures::writeFile(directory.filePath("folder/b.gpx"), gpx));
    Tracks replacing(directory.path());
    const auto source = replacing.entryIdentity(replacing.rowForFile("folder/b.gpx"));
    const auto target = replacing.entryIdentity(replacing.rowForFile("b.gpx"));
    QVERIFY(replacing.moveTrack("folder/b.gpx", {}, Tracks::ReplaceTrack));
    QCOMPARE(replacing.rowForIdentity(target), -1);
    QCOMPARE(replacing.rowForIdentity(source), replacing.rowForFile("b.gpx"));
}

void MapViewTest::selectsRouteSurfaceWithTouch()
{
    staleTrackAppearanceDoesNotChangeNextTrack();
    if (QTest::currentTestFailed())
        return;
    trackIdentityFollowsMovesAndRejectsReplacements();
    if (QTest::currentTestFailed())
        return;
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QByteArray gpx = R"(<gpx version="1.1" creator="OsmAndRouterV2" xmlns="http://www.topografix.com/GPX/1/1" xmlns:osmand="https://osmand.net"><trk><trkseg><trkpt lat="0" lon="-0.004"/><trkpt lat="0" lon="0"/><trkpt lat="0" lon="0.004"/>
      <extensions><osmand:route><osmand:segment startTrkptIdx="0" length="2" types="0,1"/><osmand:segment startTrkptIdx="1" length="2" types="0,2"/></osmand:route>
      <osmand:types><osmand:type t="highway" v="path"/><osmand:type t="surface" v="gravel"/><osmand:type t="surface" v="asphalt"/></osmand:types></extensions></trkseg></trk></gpx>)";
    QVERIFY(QDir().mkpath(directory.filePath("tracks")));
    QVERIFY(MapDownloadFixtures::writeFile(directory.filePath("tracks/route.gpx"), gpx));
    Tracks tracks(directory.filePath("tracks"));
    const int row = tracks.rowForFile("route.gpx");
    QVERIFY(row >= 0);
    QVERIFY(tracks.setShown(row, true));
    QVERIFY(!tracks.setBatchAppearance({"route.gpx"}, {{"coloring", "routeInfo_nonexistent"}}));
    QVERIFY(tracks.appearance(row).value("coloring").toString().isEmpty());
    TrackRenderingWindow rendering;
    rendering.open(tracks, {0, 0});
    if (QTest::currentTestFailed())
        return;
    auto *window = rendering.window;
    auto *touch = QTest::createTouchDevice();
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    const auto tap = [&](const char *name) { return CheckedTouch::tapControl(window, touch, item(name)); };
    openTrackAppearance(window, touch);
    if (QTest::currentTestFailed())
        return;
    const QList<QPair<QString, QString>> colorings{
        {QStringLiteral("routeInfo_surface"), QStringLiteral("track-route-surface-choice.png")},
        {QStringLiteral("routeInfo_roadClass"), QStringLiteral("track-route-road-type-choice.png")},
        {QStringLiteral("routeInfo_smoothness"), {}},
        {QStringLiteral("routeInfo_tracktype"), {}},
        {QStringLiteral("routeInfo_winter_ice_road"), {}},
        {QStringLiteral("routeInfo_roadClass"), {}},
    };
    for (const auto &[value, screenshot] : colorings) {
        QVERIFY(tap("trackColoring"));
        const auto selector = QStringLiteral("trackColoring-") + value;
        QTRY_VERIFY(item(selector.toLatin1().constData())
                    && item(selector.toLatin1().constData())->isVisible()
                    && item(selector.toLatin1().constData())->isEnabled());
        QVERIFY(tap(selector.toLatin1().constData()));
        QTRY_COMPARE(item("trackColoring")->property("currentValue").toString(), value);
        if (!screenshot.isEmpty())
            saveScreenshot(window, screenshot);
    }
    auto *scroll = item("trackAppearanceScroll");
    QVERIFY(scroll);
    auto *flick = scroll->property("contentItem").value<QQuickItem *>();
    QVERIFY(flick);
    flick->setProperty("contentY", flick->property("contentHeight").toReal() - flick->height());
    QTRY_VERIFY(item("saveTrackAppearance") && item("saveTrackAppearance")->isVisible());
    QVERIFY(tap("saveTrackAppearance"));
    QTRY_COMPARE(tracks.appearance(row).value("coloring").toString(), QStringLiteral("routeInfo_roadClass"));
    Tracks reopened(directory.filePath("tracks"));
    QCOMPARE(reopened.appearance(reopened.rowForFile("route.gpx")).value("coloring").toString(), QStringLiteral("routeInfo_roadClass"));
    const auto reopenedSegments = reopened.visibleSegments();
    QVERIFY(!reopenedSegments.isEmpty());
    QCOMPARE(reopenedSegments.first().routeInfoAttribute, QStringLiteral("routeInfo_roadClass"));
    const auto exported = directory.filePath("exported.gpx");
    QVERIFY(reopened.exportGpx("route.gpx", QUrl::fromLocalFile(exported)));
    QVERIFY(QDir().mkpath(directory.filePath("exported-tracks")));
    Tracks exportedTracks(directory.filePath("exported-tracks"));
    QVERIFY(exportedTracks.importGpx(QUrl::fromLocalFile(exported)));
    QCOMPARE(exportedTracks.appearance(exportedTracks.rowForFile("exported.gpx")).value("coloring").toString(),
             QStringLiteral("routeInfo_roadClass"));
    QByteArray modern = gpx;
    modern.replace("<trk><trkseg>", "<extensions><osmand:coloring_type>route_info_smoothness</osmand:coloring_type></extensions><trk><trkseg>");
    QVERIFY(MapDownloadFixtures::writeFile(directory.filePath("modern.gpx"), modern));
    QVERIFY(exportedTracks.importGpx(QUrl::fromLocalFile(directory.filePath("modern.gpx"))));
    QCOMPARE(exportedTracks.appearance(exportedTracks.rowForFile("modern.gpx")).value("coloring").toString(),
             QStringLiteral("routeInfo_smoothness"));
    QVERIFY(QFile::remove(directory.filePath("tracks/selection.ini")));
    QVERIFY(QDir().mkdir(directory.filePath("tracks/selection.ini")));
    QVERIFY(!tracks.setBatchAppearance({"route.gpx"}, {{"coloring", "speed"}}));
    QCOMPARE(tracks.appearance(row).value("coloring").toString(), QStringLiteral("routeInfo_roadClass"));
    QVERIFY(!tracks.error().isEmpty());
}

void MapViewTest::colorsTracksByElevationWithTouch()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QByteArray gpx = "<gpx version=\"1.1\"><extensions><coloring_type>route_info_surface</coloring_type></extensions><trk><trkseg>"
        "<trkpt lat=\"0\" lon=\"0\"><ele>10</ele></trkpt>"
        "<trkpt lat=\"0\" lon=\"0.004\"><ele>60</ele></trkpt>"
        "</trkseg></trk></gpx>";
    QVERIFY(QDir().mkpath(directory.filePath("tracks")));
    QVERIFY(QDir().mkpath(directory.filePath("color-palette")));
    QVERIFY(MapDownloadFixtures::writeFile(directory.filePath("color-palette/route_elevation_test.txt"), "0,0,0,255\n1,0,0,255\n"));
    QVERIFY(MapDownloadFixtures::writeFile(directory.filePath("color-palette/route_elevation_initial.txt"), "0,255,0,255\n1,255,0,255\n"));
    QVERIFY(MapDownloadFixtures::writeFile(directory.filePath("tracks/elevation.gpx"), gpx));
    Tracks tracks(directory.filePath("tracks"));
    const int row = tracks.rowForFile("elevation.gpx");
    QVERIFY(row >= 0);
    QVERIFY(tracks.setShown(row, true));
    QVERIFY(tracks.setGradientAppearance(row, {}, "bold", "elevation"));
    QVERIFY(tracks.setBatchAppearance({"elevation.gpx"}, {{"gradientPalette", "initial"}}));
    TrackRenderingWindow rendering;
    rendering.open(tracks, {0.002, 0});
    if (QTest::currentTestFailed())
        return;
    auto *window = rendering.window;
    auto *map = rendering.map;
    saveScreenshot(window, QStringLiteral("track-palette-before-initial.png"));
    QImage initialPalette;
    QTRY_VERIFY(showsTrack(initialPalette = mapImage(window), 0xffff00ff));
    saveScreenshot(window, QStringLiteral("track-palette-before.png"));
    QVERIFY(!showsTrack(initialPalette, 0xff0000ff));
    auto *touch = QTest::createTouchDevice();
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    const auto tap = [&](const char *name) { return CheckedTouch::tapControl(window, touch, item(name)); };
    openTrackAppearance(window, touch);
    if (QTest::currentTestFailed())
        return;
    QVERIFY(tap("trackColoring"));
    QTRY_VERIFY(item("trackColoring-elevation") && item("trackColoring-elevation")->isVisible());
    QVERIFY(tap("trackColoring-elevation"));
    QTRY_COMPARE(item("trackColoring")->property("currentValue").toString(), QStringLiteral("elevation"));
    auto *palette = item("trackGradientPalette");
    QTRY_VERIFY(palette && palette->isVisible());
    auto *accessiblePalette = QAccessible::queryAccessibleInterface(palette);
    QVERIFY(accessiblePalette);
    QCOMPARE(accessiblePalette->role(), QAccessible::ComboBox);
    QCOMPARE(accessiblePalette->text(QAccessible::Name), QStringLiteral("Track gradient palette"));
    QVERIFY(tap("trackGradientPalette"));
    QTRY_VERIFY(item("trackGradientPalette-test") && item("trackGradientPalette-test")->isVisible());
    QVERIFY(tap("trackGradientPalette-test"));
    QTRY_COMPARE(palette->property("currentValue").toString(), QStringLiteral("test"));
    saveScreenshot(window, QStringLiteral("phone-track-color-by-elevation.png"));
    auto *save = item("saveTrackAppearance");
    QTRY_VERIFY(save && save->isVisible());
    auto *appearanceScroll = item("trackAppearanceScroll");
    QVERIFY(appearanceScroll);
    auto *appearanceFlick = appearanceScroll->property("contentItem").value<QQuickItem *>();
    QVERIFY(appearanceFlick);
    const QPoint start = appearanceScroll->mapToScene({appearanceScroll->width() * .5, appearanceScroll->height() - 40}).toPoint();
    const QPoint end = start - QPoint(0, 250);
    QTest::touchEvent(window, touch).press(0, start, window);
    QTest::touchEvent(window, touch).move(0, end, window);
    QTest::touchEvent(window, touch).release(0, end, window);
    auto *appearanceContent = appearanceFlick->property("contentItem").value<QQuickItem *>();
    QVERIFY(appearanceContent && save);
    const auto saveCenter = save->mapToItem(appearanceContent, QPointF(save->width() / 2, save->height() / 2));
    const auto appearanceOrigin = appearanceFlick->property("originY").toReal();
    const auto appearanceMaximum = qMax(appearanceOrigin, appearanceOrigin
        + appearanceFlick->property("contentHeight").toReal() - appearanceFlick->height());
    appearanceFlick->setProperty("contentY", qBound(appearanceOrigin,
        saveCenter.y() - appearanceFlick->height() / 2, appearanceMaximum));
    QTRY_VERIFY(save->isVisible() && appearanceFlick->contains(save->mapToItem(
        appearanceFlick, QPointF(save->width() / 2, save->height() / 2))));
    appearanceFlick->setProperty("contentY", appearanceFlick->property("contentHeight").toReal() - appearanceFlick->height());
    QTRY_VERIFY(window->contentItem()->contains(sceneCenter(save)));
    QVERIFY(tap("saveTrackAppearance"));
    QTRY_COMPARE(tracks.appearance(row).value("coloring").toString(), QStringLiteral("elevation"));
    const auto visibleSegments = tracks.visibleSegments();
    QVERIFY(!visibleSegments.isEmpty());
    QCOMPARE(visibleSegments.first().colors.size(), 2);
    QCOMPARE(tracks.appearance(row).value("gradientPalette").toString(), QStringLiteral("test"));
    QCOMPARE(visibleSegments.first().colors, (QList<quint32>{0xff0000ff, 0xff0000ff}));
    QCOMPARE(map->tracks(), &tracks);
    Tracks reopened(directory.filePath("tracks"));
    const auto persisted = reopened.appearance(reopened.rowForFile("elevation.gpx"));
    QCOMPARE(persisted.value("gradientPalette").toString(), QStringLiteral("test"));
    auto *stack = window->property("pageStack").value<QObject *>();
    QVERIFY(stack);
    auto *layers = stack->property("layers").value<QObject *>();
    QVERIFY(layers);
    QVERIFY(item("trackOverviewPage") && QMetaObject::invokeMethod(item("trackOverviewPage"), "closeRequested"));
    waitForLayers(window);
    if (QTest::currentTestFailed())
        return;
    if (item("tracksPage") && item("tracksPage")->isVisible()) {
        QVERIFY(QMetaObject::invokeMethod(item("tracksPage"), "closeRequested"));
        waitForLayers(window);
        if (QTest::currentTestFailed())
            return;
    }
    QTRY_COMPARE(layers->property("depth").toInt(), 1);
    QVERIFY(map->isVisible());
    saveScreenshot(window, QStringLiteral("track-palette-after-initial.png"));
    QTRY_VERIFY(showsTrack(mapImage(window), 0xff0000ff));
    saveScreenshot(window, QStringLiteral("track-palette-after.png"));
}

void MapViewTest::batchTrackSettingsSignal()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QByteArray gpx = "<gpx version=\"1.1\"><trk><trkseg>"
        "<trkpt lat=\"56\" lon=\"24\"/><trkpt lat=\"56.01\" lon=\"24.01\"/>"
        "</trkseg></trk></gpx>";
    QVERIFY(MapDownloadFixtures::writeFile(directory.filePath("one.gpx"), gpx));
    QVERIFY(MapDownloadFixtures::writeFile(directory.filePath("two.gpx"), gpx));
    Tracks tracks(directory.path());
    const int one = tracks.rowForFile("one.gpx");
    const int two = tracks.rowForFile("two.gpx");
    QVERIFY(one >= 0);
    QVERIFY(two >= 0);
    QSignalSpy changed(&tracks, &Tracks::backupSettingsChanged);
    QVERIFY(changed.isValid());
    QVERIFY(tracks.setBatchAppearance({"one.gpx", "two.gpx"}, {{"width", "bold"}}));
    QCOMPARE(changed.size(), 1);
    QCOMPARE(tracks.appearance(one).value("width").toString(), QStringLiteral("bold"));
    QCOMPARE(tracks.appearance(two).value("width").toString(), QStringLiteral("bold"));
    Tracks reopened(directory.path());
    QCOMPARE(reopened.appearance(reopened.rowForFile("one.gpx")).value("width").toString(), QStringLiteral("bold"));
    QCOMPARE(reopened.appearance(reopened.rowForFile("two.gpx")).value("width").toString(), QStringLiteral("bold"));
    QVERIFY(tracks.setBatchAppearance({"one.gpx", "two.gpx"}, {{"width", "bold"}}));
    QCOMPARE(changed.size(), 1);
    const QVariantMap distanceSplit{{QStringLiteral("type"), QStringLiteral("distance")},
                                    {QStringLiteral("interval"), 500.0}};
    QVERIFY(tracks.setBatchAppearance({"one.gpx", "two.gpx"}, {{"split", distanceSplit}}));
    QCOMPARE(changed.size(), 2);
    QCOMPARE(tracks.splitOptions(one), distanceSplit);
    QCOMPARE(tracks.splitOptions(two), distanceSplit);
    QVERIFY(tracks.setBatchAppearance({"one.gpx", "two.gpx"}, {{"split", distanceSplit}}));
    QCOMPARE(changed.size(), 2);
    QVERIFY(!tracks.setBatchAppearance({"one.gpx", "missing.gpx"}, {{"width", "thin"}}));
    QCOMPARE(changed.size(), 2);
    QCOMPARE(tracks.appearance(one).value("width").toString(), QStringLiteral("bold"));
    QCOMPARE(tracks.appearance(two).value("width").toString(), QStringLiteral("bold"));

    QSignalSpy visibility(&tracks, &Tracks::visibilityChanged);
    QVERIFY(visibility.isValid());
    const QVariantMap rejectedSplit{{QStringLiteral("type"), QStringLiteral("time")},
                                    {QStringLiteral("interval"), 30}};
    const auto oneAppearance = tracks.appearance(one);
    const auto twoAppearance = tracks.appearance(two);
    QVERIFY(!tracks.setBatchAppearance({"one.gpx", "two.gpx"},
                                       {{"width", "thin"}, {"split", rejectedSplit}, {"showArrows", "true"}}));
    QCOMPARE(changed.size(), 2);
    QCOMPARE(visibility.size(), 0);
    QCOMPARE(tracks.appearance(one), oneAppearance);
    QCOMPARE(tracks.appearance(two), twoAppearance);
    QCOMPARE(tracks.splitOptions(one), distanceSplit);
    QCOMPARE(tracks.splitOptions(two), distanceSplit);
}

void MapViewTest::trackAppearanceSignalContracts()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QByteArray gpx = "<gpx version=\"1.1\"><trk><trkseg>"
        "<trkpt lat=\"56\" lon=\"24\"/><trkpt lat=\"56.01\" lon=\"24.01\"/>"
        "</trkseg></trk></gpx>";
    QVERIFY(MapDownloadFixtures::writeFile(directory.filePath("visible.gpx"), gpx));
    QStringList signalOrder;
    Tracks tracks(directory.path());
    const int row = tracks.rowForFile("visible.gpx");
    QVERIFY(row >= 0);
    QVERIFY(tracks.setAppearance(row, QStringLiteral("#123456"), QStringLiteral("12")));

    connect(&tracks, &Tracks::visibilityChanged, &tracks, [&] {
        signalOrder.append(QStringLiteral("visibility"));
    });
    connect(&tracks, &Tracks::backupSettingsChanged, &tracks, [&] {
        signalOrder.append(QStringLiteral("settings"));
    });

    QVERIFY(tracks.setAppearance(row, QStringLiteral("#123456"), QStringLiteral("12")));
    QCOMPARE(signalOrder, QStringList{QStringLiteral("visibility")});

    signalOrder.clear();
    QVERIFY(tracks.setBatchAppearance({"visible.gpx"}, {{"width", "12"}}));
    QVERIFY(signalOrder.isEmpty());

    const QVariantMap split{{"type", "distance"}, {"interval", 500.0}};
    QVERIFY(tracks.setBatchAppearance({"visible.gpx", "visible.gpx"}, {{"width", "bold"}, {"split", split}}));
    QCOMPARE(signalOrder, (QStringList{QStringLiteral("visibility"), QStringLiteral("settings")}));
    QCOMPARE(tracks.appearance(row).value("width").toString(), QStringLiteral("bold"));
    QCOMPARE(tracks.splitOptions(row), split);
}
