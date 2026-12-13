#include <OsmAndCore/QtExtensions.h>
#include <OsmAndCore/GpxDocument.h>

#include "MapViewTest.h"
#include "mapview/TestSupport.h"
#include "map/MapView.h"
#include "backup/PlaceBackup.h"
#include "backup/OsfArchive.h"
#include "tracks/TrackList.h"
#include <QSemaphore>
#include "tracks/TrackActivity.h"
#include "tracks/RouteInfoClassifier.h"
#include "map/MapStyles.h"
#include <OsmAndCore/Map/MapStylesCollection.h>
#include <OsmAndCore/Map/ResolvedMapStyle.h>
#include "fixtures/MapDownloadFixtures.h"

#include <QAccessible>
#include <QByteArray>
#include <QBuffer>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QSettings>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTimeZone>
#include <QXmlStreamReader>
#include <QtTest>

#include <algorithm>

using namespace MapViewTestSupport;

void MapViewTest::importsKmlAndKmzTracks()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QByteArray kml = R"(<kml xmlns="http://www.opengis.net/kml/2.2" xmlns:g="http://www.google.com/kml/ext/2.2">
        <Document><name>Weekend</name><Folder><name>Trips</name>
          <Placemark><name>Cabin</name><description>Near the lake &amp; forest</description>
            <Point><coordinates>24.1,56.9,42</coordinates></Point></Placemark>
          <Placemark><name>Walk</name><MultiGeometry>
            <LineString><coordinates>24.1,56.9 24.2,57</coordinates></LineString>
            <g:Track><when>2026-01-02T03:04:05Z</when><when>2026-01-02T03:14:05Z</when>
              <g:coord>24.2 57 16</g:coord><g:coord>24.3 57.1 18</g:coord></g:Track>
          </MultiGeometry></Placemark>
        </Folder></Document></kml>)";
    const auto kmlPath = directory.filePath(QStringLiteral("Weekend.KML"));
    QVERIFY(MapDownloadFixtures::writeFile(kmlPath, kml));
    const auto kmzPath = directory.filePath(QStringLiteral("Weekend.kmz"));
    {
        QFile output(kmzPath);
        QVERIFY(output.open(QIODevice::WriteOnly));
        auto zip = OsfArchive::openZipWriter(output);
        QVERIFY(zip);
        QBuffer input;
        input.setData(kml);
        QVERIFY(input.open(QIODevice::ReadOnly));
        QVERIFY(OsfArchive::writeEntry(zip.get(), QStringLiteral("doc.kml"), input));
        QCOMPARE(archive_write_close(zip.get()), ARCHIVE_OK);
    }

    const auto library = directory.filePath(QStringLiteral("tracks"));
    Tracks tracks(library);
    QVERIFY(tracks.importGpx(QUrl::fromLocalFile(kmlPath)));
    QVERIFY(tracks.importGpx(QUrl::fromLocalFile(kmzPath)));
    QCOMPARE(tracks.rowCount(), 2);
    const QDir root(library);
    for (const auto &name : {QStringLiteral("Weekend.gpx"), QStringLiteral("Weekend (2).gpx")}) {
        const auto document = OsmAnd::GpxDocument::loadFrom(root.filePath(name));
        QVERIFY(document);
        QCOMPARE(document->points.size(), 1);
        const auto point = document->points.first();
        QCOMPARE(point->name, QStringLiteral("Cabin"));
        QCOMPARE(point->description, QStringLiteral("Near the lake & forest"));
        QCOMPARE(point->type, QStringLiteral("Trips"));
        QCOMPARE(point->position.latitude, 56.9);
        QCOMPARE(point->elevation, 42.0);
        QCOMPARE(document->tracks.size(), 1);
        QCOMPARE(document->tracks.first()->segments.size(), 2);
        const auto timed = document->tracks.first()->segments.last()->points;
        QCOMPARE(timed.size(), 2);
        QCOMPARE(timed.first()->timestamp, QDateTime::fromString(QStringLiteral("2026-01-02T03:04:05Z"), Qt::ISODate));
    }
    const auto invalid = directory.filePath(QStringLiteral("Invalid.kml"));
    QVERIFY(MapDownloadFixtures::writeFile(invalid, QByteArrayLiteral("<kml><Placemark><Point>")));
    QVERIFY(!tracks.importGpx(QUrl::fromLocalFile(invalid)));
    QCOMPARE(tracks.rowCount(), 2);
    QVERIFY(!root.exists(QStringLiteral("Invalid.gpx")));
    QCOMPARE(Tracks(library).rowCount(), 2);
}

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
    engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 800},
                                 {QStringLiteral("tracks"), QVariant::fromValue(&tracks)}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window && QTest::qWaitForWindowActive(window));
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

void MapViewTest::refreshesDownloadedTrack()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto trackDirectory = directory.filePath(QStringLiteral("tracks"));
    QVERIFY(QDir().mkpath(trackDirectory));
    const auto path = QDir(trackDirectory).filePath(QStringLiteral("download.gpx"));
    const QByteArray first("<gpx version=\"1.1\"><trk><trkseg><trkpt lat=\"48\" lon=\"11\"/></trkseg></trk></gpx>");
    const QByteArray replacement("<gpx version=\"1.1\"><trk><trkseg><trkpt lat=\"49\" lon=\"12\"/></trkseg></trk></gpx>");
    QVERIFY(MapDownloadFixtures::writeFile(path, first));
    Tracks tracks(trackDirectory);
    QSignalSpy removed(&tracks, &Tracks::trackRemoved);
    int row = tracks.rowForFile(QStringLiteral("download.gpx"));
    QVERIFY(row >= 0);
    QVERIFY(tracks.setShown(row, false));
    QVERIFY(tracks.setGradientAppearance(row, {}, {}, QStringLiteral("elevation")));
    QVERIFY(MapDownloadFixtures::writeFile(path, replacement));
    tracks.refreshDownloadedTrack(QUrl::fromLocalFile(path));
    row = tracks.rowForFile(QStringLiteral("download.gpx"));
    QVERIFY(row >= 0);
    QVERIFY(!tracks.shownFiles().contains(QStringLiteral("download.gpx")));
    QCOMPARE(tracks.appearance(row).value(QStringLiteral("coloring")).toString(), QStringLiteral("elevation"));
    QVERIFY(QDir().mkpath(directory.filePath(QStringLiteral("maps/backup"))));
    const auto backup = directory.filePath(QStringLiteral("maps/backup/download.gpx"));
    QVERIFY(QFile::rename(path, backup));
    tracks.refreshDownloadedTrack(QUrl::fromLocalFile(path));
    QCOMPARE(tracks.rowForFile(QStringLiteral("download.gpx")), -1);
    QCOMPARE(removed.size(), 0);
    QVERIFY(MapDownloadFixtures::writeFile(QDir(trackDirectory).filePath(QStringLiteral("other.gpx")), first));
    tracks.refreshDownloadedTrack(QUrl::fromLocalFile(QDir(trackDirectory).filePath(QStringLiteral("other.gpx"))));
    QVERIFY(tracks.setShown(tracks.rowForFile(QStringLiteral("other.gpx")), false));
    QVERIFY(QFile::rename(backup, path));
    tracks.refreshDownloadedTrack(QUrl::fromLocalFile(path));
    row = tracks.rowForFile(QStringLiteral("download.gpx"));
    QVERIFY(row >= 0);
    QVERIFY(!tracks.shownFiles().contains(QStringLiteral("download.gpx")));
    QCOMPARE(tracks.appearance(row).value(QStringLiteral("coloring")).toString(), QStringLiteral("elevation"));
    Tracks reopened(trackDirectory);
    QVERIFY(!reopened.shownFiles().contains(QStringLiteral("download.gpx")));
    QCOMPARE(reopened.appearance(reopened.rowForFile(QStringLiteral("download.gpx"))).value(QStringLiteral("coloring")).toString(),
             QStringLiteral("elevation"));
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
    QCOMPARE(reopened.visibleSegments()[0].colors, segments[0].colors);
    QVERIFY(QDir().mkpath(directory.filePath("palette-data/color-palette")));
    QVERIFY(QDir().mkpath(directory.filePath("palette-data/tracks")));
    QVERIFY(MapDownloadFixtures::writeFile(directory.filePath("palette-data/color-palette/route_elevation_test.txt"),
                                           "0,0,0,255\n1,255,0,0\n"));
    QVERIFY(MapDownloadFixtures::writeFile(directory.filePath("palette-data/tracks/elevation.gpx"), gpx));
    Tracks paletteTracks(directory.filePath("palette-data/tracks"));
    QVERIFY(paletteTracks.setGradientAppearance(0, {}, {}, "elevation"));
    QVERIFY(paletteTracks.setBatchAppearance({"elevation.gpx"}, {{"gradientPalette", "test"}}));
    QCOMPARE(paletteTracks.visibleSegments()[0].colors.first(), quint32(0xff0000ff));
    QCOMPARE(paletteTracks.visibleSegments()[0].colors.last(), quint32(0xffff0000));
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
        if (segment.points.first().x() == 24 && segment.points.size() == 2
            && segment.elevations.first() == 100) {
            QCOMPARE(segment.colors.last(), quint32(0xffd4ef32));
            foundFlat = true;
        }
    }
    QVERIFY(foundFlat);
}

void MapViewTest::rendersSlopeGradient()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QByteArray gpx = R"(<gpx version="1.1"><trk><trkseg>
      <trkpt lat="0" lon="-0.004"><ele>0</ele></trkpt>
      <trkpt lat="0" lon="-0.002"><ele>11.122</ele></trkpt>
      <trkpt lat="0" lon="0"><ele>22.244</ele></trkpt>
      <trkpt lat="0" lon="0.002"><ele>33.366</ele></trkpt>
      <trkpt lat="0" lon="0.004"><ele>44.488</ele></trkpt>
      </trkseg></trk></gpx>)";
    QVERIFY(MapDownloadFixtures::writeFile(directory.filePath("slope.gpx"), gpx));
    const QByteArray descending = R"(<gpx version="1.1"><trk><trkseg>
      <trkpt lat="0" lon="-0.004"><ele>44.488</ele></trkpt>
      <trkpt lat="0" lon="-0.002"><ele>33.366</ele></trkpt>
      <trkpt lat="0" lon="0"><ele>22.244</ele></trkpt>
      <trkpt lat="0" lon="0.002"><ele>11.122</ele></trkpt>
      <trkpt lat="0" lon="0.004"><ele>0</ele></trkpt>
      </trkseg></trk></gpx>)";
    QVERIFY(MapDownloadFixtures::writeFile(directory.filePath("descending.gpx"), descending));
    Tracks tracks(directory.path());
    const int row = tracks.rowForFile("slope.gpx");
    QVERIFY(row >= 0);
    const int descendingRow = tracks.rowForFile("descending.gpx");
    QVERIFY(descendingRow >= 0);
    QVERIFY(tracks.setShown(descendingRow, false));
    QVERIFY(tracks.setShown(row, true));
    QVERIFY(tracks.setGradientAppearance(row, {}, "bold", "slope"));
    QTRY_VERIFY(!tracks.visibleSegments().first().colors.isEmpty());
    const auto color = tracks.visibleSegments().first().colors[2];
    QVERIFY(color != quint32(0xffc8c8c8));
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 800},
                                 {QStringLiteral("tracks"), QVariant::fromValue(&tracks)}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    if (window && qEnvironmentVariableIsSet("OSMLIN_TEST_MAXIMIZED"))
        window->showMaximized();
    QVERIFY(window && QTest::qWaitForWindowActive(window));
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    map->restoreMaps({QUrl::fromLocalFile(QStringLiteral(OSMLIN_TEST_MAP))}, {0, 0}, 16);
    QTRY_VERIFY(map->mapAvailable());
    QTRY_VERIFY(showsTrack(mapImage(window), color));
    saveScreenshot(window, QStringLiteral("track-slope-rendered.png"));
    QVERIFY(tracks.setShown(tracks.rowForFile("slope.gpx"), false));
    QVERIFY(tracks.setShown(descendingRow, true));
    QVERIFY(tracks.setBatchAppearance({"slope.gpx", "descending.gpx"}, {{"coloring", "slope"}, {"width", "bold"}}));
    QTRY_VERIFY(!tracks.visibleSegments().isEmpty() && !tracks.visibleSegments().first().colors.isEmpty());
    const auto descendingColor = tracks.visibleSegments().first().colors[2];
    QVERIFY(descendingColor != color);
    QTRY_VERIFY(showsTrack(mapImage(window), descendingColor));
    saveScreenshot(window, QStringLiteral("track-slope-batch-rendered.png"));
}

void MapViewTest::selectsSlopeWithTouch_data()
{
    QTest::addColumn<bool>("relative");
    QTest::newRow("fixed") << false;
    QTest::newRow("relative") << true;
}

void MapViewTest::selectsSlopeWithTouch()
{
    QFETCH(bool, relative);
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto trackPath = directory.filePath("tracks");
    const auto palettePath = directory.filePath("color-palette");
    QVERIFY(QDir().mkpath(trackPath));
    QVERIFY(QDir().mkpath(palettePath));
    const QDir palettes(palettePath);
    QVERIFY(MapDownloadFixtures::writeFile(palettes.filePath("route_relative_slope_custom.txt"),
                                          "# Slope fractions\nNaN,10,20,30\n0,0,0,0,64\n1,200,0,0,192\n-1,0,255,0\n"));
    if (!relative) {
        QVERIFY(MapDownloadFixtures::writeFile(palettes.filePath("route_slope_custom.txt"),
                                              "NaN,10,20,30\n0,0,0,0,64\n0.1,200,0,0,192\n-1,0,255,0\n"));
    }
    const QByteArray gpx = R"(<gpx version="1.1"><trk><trkseg>
      <trkpt lat="0" lon="-0.004"><ele>0</ele></trkpt>
      <trkpt lat="0" lon="-0.002"><ele>11</ele></trkpt>
      <trkpt lat="0" lon="0"><ele>22</ele></trkpt>
      <trkpt lat="0" lon="0.002"><ele>33</ele></trkpt>
      <trkpt lat="0" lon="0.004"><ele>44</ele></trkpt>
      </trkseg></trk></gpx>)";
    QVERIFY(MapDownloadFixtures::writeFile(QDir(trackPath).filePath("slope.gpx"), gpx));
    Tracks tracks(trackPath);
    QCOMPARE(tracks.gradientPalettes("slope").size(), 2);
    const int row = tracks.rowForFile("slope.gpx");
    QVERIFY(row >= 0);
    QVERIFY(tracks.setShown(row, true));
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 800},
                                 {QStringLiteral("tracks"), QVariant::fromValue(&tracks)}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window && QTest::qWaitForWindowActive(window));
    auto *action = window->findChild<QObject *>(QStringLiteral("tracksAction"));
    QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
    auto *touch = QTest::createTouchDevice();
    const auto item = [window](const char *name) { return sceneItem(window->contentItem(), QString::fromLatin1(name)); };
    const auto tap = [&](const QPoint &position) {
        QVERIFY(QRect(QPoint(), window->size()).contains(position));
        QTest::touchEvent(window, touch).press(0, position, window);
        QTest::touchEvent(window, touch).release(0, position, window);
    };
    QTRY_VERIFY(item("trackEntry") && item("trackEntry")->isVisible());
    waitForLayers(window);
    tap(item("trackEntry")->mapToScene(QPointF(40, item("trackEntry")->height() / 2)).toPoint());
    QTRY_VERIFY(item("trackAppearance") && item("trackAppearance")->isVisible());
    waitForLayers(window);
    tap(sceneCenter(item("trackAppearance")));
    QTRY_VERIFY(item("trackColoring") && item("trackColoring")->isVisible());
    tap(sceneCenter(item("trackColoring")));
    QTRY_VERIFY(item("trackColoring-slope") && item("trackColoring-slope")->isVisible());
    tap(sceneCenter(item("trackColoring-slope")));
    QTRY_COMPARE(item("trackColoring")->property("currentValue").toString(), QStringLiteral("slope"));
    QTRY_VERIFY(item("trackGradientPalette") && item("trackGradientPalette")->isVisible());
    tap(sceneCenter(item("trackGradientPalette")));
    QTRY_VERIFY(item("trackGradientPalette-custom") && item("trackGradientPalette-custom")->isVisible());
    tap(sceneCenter(item("trackGradientPalette-custom")));
    QTRY_COMPARE(item("trackGradientPalette")->property("currentValue").toString(), QStringLiteral("custom"));
    saveScreenshot(window, QStringLiteral("phone-track-color-by-slope.png"));
    QTRY_VERIFY(item("saveTrackAppearance") && item("saveTrackAppearance")->isVisible());
    tap(sceneCenter(item("saveTrackAppearance")));
    QTRY_COMPARE(tracks.appearance(row).value("coloring").toString(), QStringLiteral("slope"));
    QCOMPARE(tracks.appearance(row).value("gradientPalette").toString(), QStringLiteral("custom"));
    // Read a separate copy of the actual file, not Tracks' in-memory state or
    // QSettings' cache for the original path.
    QFile persisted(QDir(trackPath).filePath("selection.ini"));
    QVERIFY(persisted.open(QIODevice::ReadOnly));
    const QByteArray persistedBytes = persisted.readAll();
    QVERIFY(!persistedBytes.isEmpty());
    const auto oraclePath = directory.filePath("persisted-oracle.ini");
    QVERIFY(MapDownloadFixtures::writeFile(oraclePath, persistedBytes));
    QSettings oracle(oraclePath, QSettings::IniFormat);
    const auto savedAppearance = oracle.value("appearance").toMap().value("slope.gpx").toMap();
    QCOMPARE(savedAppearance.value("coloring").toString(), QStringLiteral("slope"));
    QCOMPARE(savedAppearance.value("gradientPalette").toString(), QStringLiteral("custom"));
    QTRY_VERIFY(!tracks.visibleSegments().isEmpty() && tracks.visibleSegments().first().colors.size() == 5);
    const auto customColors = tracks.visibleSegments().first().colors;
    QCOMPARE(customColors.first(), qRgba(10, 20, 30, 255));
    const auto uphill = QColor::fromRgba(customColors.at(2));
    if (relative) {
        QVERIFY(uphill.red() >= 199);
        QVERIFY(uphill.alpha() >= 191);
    } else {
        QVERIFY(uphill.red() >= 98 && uphill.red() <= 100);
        QVERIFY(uphill.alpha() >= 126 && uphill.alpha() <= 128);
    }
    Tracks reopened(trackPath);
    QCOMPARE(reopened.appearance(reopened.rowForFile("slope.gpx")).value("coloring").toString(), QStringLiteral("slope"));
    QCOMPARE(reopened.appearance(reopened.rowForFile("slope.gpx")).value("gradientPalette").toString(), QStringLiteral("custom"));
    QVERIFY(tracks.setBatchAppearance({"slope.gpx"}, {{"gradientPalette", "missing"}}));
    QTRY_VERIFY(!tracks.visibleSegments().isEmpty() && tracks.visibleSegments().first().colors.size() == 5);
    const auto defaultColors = tracks.visibleSegments().first().colors;
    QCOMPARE(defaultColors.first(), qRgba(200, 200, 200, 255));
    QVERIFY(defaultColors.at(2) != customColors.at(2));

    QVERIFY(item("trackOverviewPage") && QMetaObject::invokeMethod(item("trackOverviewPage"), "closeRequested"));
    waitForLayers(window);
    auto *select = window->findChild<QObject *>(QStringLiteral("selectTracksAction"));
    QVERIFY(select && QMetaObject::invokeMethod(select, "trigger"));
    QTRY_VERIFY(item("selectAllTracks") && item("selectAllTracks")->isVisible());
    window->grabWindow();
    tap(sceneCenter(item("selectAllTracks")));
    QTRY_COMPARE(item("tracksPage")->property("selectionCount").toInt(), 1);
    tap(sceneCenter(item("selectedTracksOptions")));
    QTRY_VERIFY(item("setSelectedTrackAppearance") && item("setSelectedTrackAppearance")->isVisible());
    tap(sceneCenter(item("setSelectedTrackAppearance")));
    QTRY_VERIFY(item("batchTrackColoring") && item("batchTrackColoring")->isVisible());
    tap(sceneCenter(item("batchTrackColoring")));
    QTRY_VERIFY(item("batchTrackColoring-slope") && item("batchTrackColoring-slope")->isVisible());
    tap(sceneCenter(item("batchTrackColoring-slope")));
    QTRY_VERIFY(item("batchTrackPalette") && item("batchTrackPalette")->isVisible());
    tap(sceneCenter(item("batchTrackPalette")));
    QTRY_VERIFY(item("batchTrackPalette-custom") && item("batchTrackPalette-custom")->isVisible());
    tap(sceneCenter(item("batchTrackPalette-custom")));
    QTRY_COMPARE(item("batchTrackPalette")->property("currentValue").toString(), QStringLiteral("custom"));
    saveScreenshot(window, QStringLiteral("phone-batch-track-slope-palette.png"));
    auto *scroll = item("batchTrackAppearanceScroll");
    QVERIFY(scroll);
    auto *flick = scroll->property("contentItem").value<QQuickItem *>();
    QVERIFY(flick);
    const QPoint bottom = flick->mapToScene({flick->width() * .9, flick->height() * .9}).toPoint();
    const QPoint top = flick->mapToScene({flick->width() * .9, flick->height() * .1}).toPoint();
    for (int attempt = 0; attempt < 4 && !flick->property("atYEnd").toBool(); ++attempt) {
        auto swipe = QTest::touchEvent(window, touch, false);
        swipe.press(0, bottom, window).commit();
        for (int step = 1; step <= 8; ++step) {
            QTest::qWait(16);
            swipe.move(0, bottom + (top - bottom) * step / 8, window).commit();
        }
        swipe.release(0, top, window).commit();
        QTRY_VERIFY(!flick->property("moving").toBool());
    }
    QVERIFY(flick->property("atYEnd").toBool());
    QTRY_VERIFY(item("applyBatchTrackAppearance")
                && window->contentItem()->contains(sceneCenter(item("applyBatchTrackAppearance"))));
    saveScreenshot(window, QStringLiteral("phone-batch-track-slope-apply.png"));
    tap(sceneCenter(item("applyBatchTrackAppearance")));
    QTRY_COMPARE(tracks.appearance(row).value("gradientPalette").toString(), QStringLiteral("custom"));
    QTRY_VERIFY(!tracks.visibleSegments().isEmpty() && tracks.visibleSegments().first().colors == customColors);
    Tracks batchReopened(trackPath);
    QCOMPARE(batchReopened.appearance(batchReopened.rowForFile("slope.gpx")).value("gradientPalette").toString(),
             QStringLiteral("custom"));
}

void MapViewTest::slopeBatchAndFilter()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto trackPath = directory.filePath("tracks");
    const auto palettePath = directory.filePath("color-palette");
    QVERIFY(QDir().mkpath(trackPath));
    QVERIFY(QDir().mkpath(palettePath));
    const QDir trackFiles(trackPath);
    QVERIFY(MapDownloadFixtures::writeFile(QDir(palettePath).filePath("route_relative_slope_custom.txt"),
                                          "-1,0,255,0\n0,0,0,0\n1,255,0,0\n"));
    const QByteArray gpx = R"(<gpx version="1.1"><trk><trkseg>
      <trkpt lat="0" lon="0"><ele>0</ele></trkpt>
      <trkpt lat="0" lon="0.001"><ele>10</ele></trkpt>
      <trkpt lat="0" lon="0.002"><ele>20</ele></trkpt>
      <trkpt lat="0" lon="0.003"><ele>30</ele></trkpt>
      <trkpt lat="0" lon="0.004"><ele>40</ele></trkpt>
      </trkseg><trkseg>
      <trkpt lat="0.01" lon="0"><ele>60</ele></trkpt>
      <trkpt lat="0.01" lon="0.001"><ele>30</ele></trkpt>
      <trkpt lat="0.01" lon="0.002"><ele>20</ele></trkpt>
      <trkpt lat="0.01" lon="0.003"><ele>10</ele></trkpt>
      <trkpt lat="0.01" lon="0.004"><ele>0</ele></trkpt>
      </trkseg></trk></gpx>)";
    QVERIFY(MapDownloadFixtures::writeFile(trackFiles.filePath("one.gpx"), gpx));
    QVERIFY(MapDownloadFixtures::writeFile(trackFiles.filePath("two.gpx"), gpx));
    Tracks tracks(trackPath);
    QVERIFY(tracks.setShown(tracks.rowForFile("one.gpx"), true));
    QVERIFY(tracks.setShown(tracks.rowForFile("two.gpx"), true));
    auto started = std::make_shared<QSemaphore>();
    auto release = std::make_shared<QSemaphore>();
    auto launches = std::make_shared<std::atomic<int>>(0);
    tracks.m_slopeTestHook = [started, release, launches] {
        if (++*launches == 1) {
            started->release();
            release->tryAcquire(1, 10000);
        }
    };
    QVERIFY(tracks.setBatchAppearance({"one.gpx", "two.gpx"}, {{"coloring", "slope"}, {"gradientPalette", "custom"}}));
    QVERIFY(started->tryAcquire(1, 5000));
    QVERIFY(tracks.setBatchAppearance({"one.gpx", "two.gpx"}, {{"coloring", "speed"}}));
    QVERIFY(tracks.setBatchAppearance({"one.gpx", "two.gpx"}, {{"coloring", "slope"}, {"gradientPalette", "custom"}}));
    QCOMPARE(launches->load(), 1);
    release->release();
    QTRY_VERIFY(tracks.visibleSegments().size() == 4 && !tracks.visibleSegments()[3].colors.isEmpty());
    QCOMPARE(launches->load(), 2);
    auto segments = tracks.visibleSegments();
    for (const auto &segment : segments)
        QCOMPARE(segment.colors.size(), segment.points.size());
    // Both signs reach their own palette endpoint despite the steeper descent.
    for (qsizetype i = 0; i < segments.size(); i += 2) {
        const auto uphill = std::max_element(segments[i].colors.cbegin(), segments[i].colors.cend(),
                                             [](QRgb a, QRgb b) { return qRed(a) < qRed(b); });
        const auto downhill = std::max_element(segments[i + 1].colors.cbegin(), segments[i + 1].colors.cend(),
                                               [](QRgb a, QRgb b) { return qGreen(a) < qGreen(b); });
        QCOMPARE(*uphill, qRgb(255, 0, 0));
        QCOMPARE(*downhill, qRgb(0, 255, 0));
    }
    QVERIFY(tracks.setGpsFilterSettings("one.gpx", {{"altitude", QVariantList{10, 30}}}));
    QTRY_VERIFY(tracks.m_filteredSegments.contains("one.gpx"));
    QTRY_VERIFY(tracks.visibleSegments().size() == 4 && !tracks.visibleSegments()[3].colors.isEmpty());
    segments = tracks.visibleSegments();
    int filtered = 0;
    for (const auto &segment : segments) {
        QCOMPARE(segment.colors.size(), segment.points.size());
        if (segment.points.size() == 3)
            ++filtered;
    }
    QCOMPARE(filtered, 2);
    QVERIFY(tracks.setBatchAppearance({"one.gpx", "two.gpx"}, {{"coloring", "speed"}}));
    for (const auto &segment : tracks.visibleSegments())
        QVERIFY(!segment.colors.isEmpty());
    Tracks reopened(trackPath);
    QCOMPARE(reopened.appearance(reopened.rowForFile("one.gpx")).value("coloring").toString(), QStringLiteral("speed"));
    QVERIFY(tracks.setGpsFilterSettings("one.gpx", {}));

    // Replace the source while the old calculation is in flight. Its result
    // must not be published under the same filename.
    auto replaceStarted = std::make_shared<QSemaphore>();
    auto replaceRelease = std::make_shared<QSemaphore>();
    auto replaceLaunches = std::make_shared<std::atomic<int>>(0);
    tracks.m_slopeTestHook = [replaceStarted, replaceRelease, replaceLaunches] {
        if (++*replaceLaunches == 1) {
            replaceStarted->release();
            replaceRelease->tryAcquire(1, 10000);
        }
    };
    QVERIFY(tracks.setBatchAppearance({"one.gpx"}, {{"coloring", "slope"}}));
    QVERIFY(replaceStarted->tryAcquire(1, 5000));
    const QByteArray replacement = R"(<gpx version="1.1"><trk><trkseg>
      <trkpt lat="0" lon="0"><ele>100</ele></trkpt>
      <trkpt lat="0" lon="0.001"><ele>80</ele></trkpt>
      <trkpt lat="0" lon="0.002"><ele>60</ele></trkpt>
      <trkpt lat="0" lon="0.003"><ele>40</ele></trkpt>
      <trkpt lat="0" lon="0.004"><ele>20</ele></trkpt>
      </trkseg></trk></gpx>)";
    QVERIFY(MapDownloadFixtures::writeFile(trackFiles.filePath("one.gpx"), replacement));
    tracks.refreshDownloadedTrack(QUrl::fromLocalFile(trackFiles.filePath("one.gpx")));
    replaceRelease->release();
    QTRY_VERIFY(replaceLaunches->load() >= 2 && !tracks.m_slopeRunning);
    QVERIFY(!tracks.m_slopeSeries.value("one.gpx").segments.isEmpty());
    QVERIFY(tracks.m_slopeSeries.value("one.gpx").segments.first()[1] < 0);
    QVERIFY(!tracks.visibleSegments().isEmpty());
    const auto replacementColors = tracks.visibleSegments().first().colors;
    QCOMPARE(replacementColors.size(), qsizetype(5));

    // Finish a calculation without delivering its queued result, then reload
    // identical bytes. Only the new calculation may publish the slope series.
    const auto download = QUrl::fromLocalFile(trackFiles.filePath("one.gpx"));
    tracks.refreshSlopeDisplay();
    QVERIFY(tracks.m_slopeRunning);
    const auto finished = tracks.m_slopeWorker.future();
    QElapsedTimer timeout;
    timeout.start();
    while (!finished.isFinished() && timeout.elapsed() < 5000)
        QTest::qSleep(1);
    QVERIFY(finished.isFinished());
    QVERIFY(finished.result().contains("one.gpx"));
    QVERIFY(tracks.m_slopeRunning);
    auto reloadStarted = std::make_shared<QSemaphore>();
    auto reloadRelease = std::make_shared<QSemaphore>();
    tracks.m_slopeTestHook = [reloadStarted, reloadRelease] {
        reloadStarted->release();
        reloadRelease->tryAcquire(1, 10000);
    };
    bool prematureSeries = false;
    QObject observerContext;
    const auto observer = connect(&tracks, &Tracks::visibilityChanged, &observerContext, [&] {
        prematureSeries |= tracks.m_slopeSeries.contains("one.gpx");
    });
    tracks.refreshDownloadedTrack(download);
    QTRY_VERIFY(reloadStarted->available() > 0);
    QVERIFY(!tracks.m_slopeSeries.contains("one.gpx"));
    QVERIFY(!prematureSeries);
    QVERIFY(!tracks.visibleSegments().isEmpty());
    QCOMPARE(tracks.visibleSegments().first().colors.size(), qsizetype(0));
    disconnect(observer);
    tracks.m_slopeTestHook = {};
    reloadRelease->release();
    QTRY_VERIFY(!tracks.m_slopeRunning && tracks.m_slopeSeries.contains("one.gpx"));
    QVERIFY(!tracks.visibleSegments().isEmpty());
    QCOMPARE(tracks.visibleSegments().first().colors, replacementColors);
    QVERIFY(tracks.removeTrackFile("one.gpx"));
    QVERIFY(MapDownloadFixtures::writeFile(trackFiles.filePath("one.gpx"), gpx));
    tracks.refreshDownloadedTrack(QUrl::fromLocalFile(trackFiles.filePath("one.gpx")));
    const int recreated = tracks.rowForFile("one.gpx");
    QVERIFY(recreated >= 0);
    QVERIFY(tracks.setShown(recreated, true));
    QVERIFY(tracks.setGradientAppearance(recreated, {}, "bold", "slope"));
    QTRY_VERIFY(!tracks.m_slopeRunning && !tracks.m_slopeSeries.value("one.gpx").segments.isEmpty());
    QVERIFY(tracks.m_slopeSeries.value("one.gpx").segments.first()[1] > 0);

    auto teardownStarted = std::make_shared<QSemaphore>();
    auto teardownRelease = std::make_shared<QSemaphore>();
    auto temporary = std::make_unique<Tracks>(trackPath);
    QVERIFY(temporary->setBatchAppearance({"one.gpx", "two.gpx"}, {{"coloring", "speed"}}));
    QTRY_VERIFY(!temporary->m_slopeRunning);
    temporary->m_slopeTestHook = [teardownStarted, teardownRelease] {
        teardownStarted->release();
        teardownRelease->tryAcquire(1, 10000);
    };
    QVERIFY(temporary->setGradientAppearance(temporary->rowForFile("two.gpx"), {}, "bold", "slope"));
    QVERIFY(teardownStarted->tryAcquire(1, 5000));
    temporary.reset();
    teardownRelease->release();
}

void MapViewTest::rendersImportedRouteInfo()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QByteArray gpx = R"(<gpx version="1.1" creator="OsmAndRouterV2" xmlns="http://www.topografix.com/GPX/1/1" xmlns:osmand="https://osmand.net"><extensions><osmand:coloring_type>route_info_surface</osmand:coloring_type><osmand:width>bold</osmand:width></extensions><trk><trkseg>
      <trkpt lat="0" lon="-0.004"/><trkpt lat="0" lon="0"/><trkpt lat="0" lon="0.004"/>
      <extensions><osmand:route><osmand:segment startTrkptIdx="0" length="2" types="0,1,2,6,8"/>
      <osmand:segment startTrkptIdx="1" length="2" types="4,5,3,7,9"/></osmand:route>
      <osmand:types><osmand:type t="highway" v="residential"/><osmand:type t="smoothness" v="good"/>
      <osmand:type t="surface" v="gravel"/><osmand:type t="surface" v="asphalt"/><osmand:type t="highway" v="primary"/><osmand:type t="smoothness" v="bad"/><osmand:type t="tracktype" v="grade1"/><osmand:type t="tracktype" v="grade5"/><osmand:type t="winter_road" v="yes"/><osmand:type t="ice_road" v="yes"/></osmand:types>
      </extensions></trkseg></trk></gpx>)";
    QVERIFY(QDir().mkpath(directory.filePath("tracks")));
    QVERIFY(MapDownloadFixtures::writeFile(directory.filePath("tracks/route.gpx"), gpx));
    Tracks tracks(directory.filePath("tracks"));
    const int row = tracks.rowForFile("route.gpx");
    QVERIFY(row >= 0);
    tracks.setShown(row, true);
    const auto segments = tracks.visibleSegments();
    QCOMPARE(segments.size(), 1);
    QCOMPARE(segments.first().routeInfo.size(), 2);
    QCOMPARE(segments.first().routeInfoAttribute, QStringLiteral("routeInfo_surface"));
    QByteArray malformed = gpx;
    malformed.replace("types=\"4,5,3,7,9\"", "types=\"4,5,999,7,9\"");
    QVERIFY(QDir().mkpath(directory.filePath("bad")));
    QVERIFY(MapDownloadFixtures::writeFile(directory.filePath("bad/bad.gpx"), malformed));
    Tracks bad(directory.filePath("bad"));
    bad.setShown(bad.rowForFile("bad.gpx"), true);
    QCOMPARE(bad.visibleSegments().size(), 1);
    QVERIFY(bad.visibleSegments().first().routeInfo.isEmpty());
    QByteArray missingStarts = gpx;
    missingStarts.replace(" startTrkptIdx=\"0\"", "");
    missingStarts.replace(" startTrkptIdx=\"1\"", "");
    missingStarts.replace("</trk></gpx>", "</trk><rte><rtept lat=\"0\" lon=\"-0.004\"><extensions><osmand:trkpt_idx>0</osmand:trkpt_idx></extensions></rtept><rtept lat=\"0\" lon=\"0.004\"><extensions><osmand:trkpt_idx>2</osmand:trkpt_idx></extensions></rtept></rte></gpx>");
    QVERIFY(QDir().mkpath(directory.filePath("legacy")));
    QVERIFY(MapDownloadFixtures::writeFile(directory.filePath("legacy/legacy.gpx"), missingStarts));
    Tracks legacy(directory.filePath("legacy"));
    legacy.setShown(legacy.rowForFile("legacy.gpx"), true);
    QCOMPARE(legacy.visibleSegments().size(), 1);
    QCOMPARE(legacy.visibleSegments().first().routeInfo.size(), 2);
    QCOMPARE(legacy.visibleSegments().first().routeInfo.last().firstEdge, 1);
    QByteArray multi = missingStarts;
    multi.replace("<trk><trkseg>", "<trk><trkseg></trkseg><trkseg><trkpt lat=\"0\" lon=\"-0.01\"/></trkseg></trk><trk><trkseg>");
    multi.replace("<rte><rtept", "<rte><rtept lat=\"0\" lon=\"-0.01\"><extensions><osmand:trkpt_idx>0</osmand:trkpt_idx></extensions></rtept></rte><rte><rtept");
    QVERIFY(QDir().mkpath(directory.filePath("multi")));
    QVERIFY(MapDownloadFixtures::writeFile(directory.filePath("multi/multi.gpx"), multi));
    Tracks multiTracks(directory.filePath("multi"));
    multiTracks.setShown(multiTracks.rowForFile("multi.gpx"), true);
    QCOMPARE(multiTracks.visibleSegments().size(), 1);
    QCOMPARE(multiTracks.visibleSegments().first().routeInfo.size(), 2);
    QByteArray explicitBad = gpx;
    explicitBad.replace("</trk></gpx>", "</trk><rte><rtept lat=\"0\" lon=\"0\"><extensions><osmand:trkpt_idx>bad</osmand:trkpt_idx></extensions></rtept></rte></gpx>");
    QVERIFY(QDir().mkpath(directory.filePath("explicit-bad")));
    QVERIFY(MapDownloadFixtures::writeFile(directory.filePath("explicit-bad/explicit.gpx"), explicitBad));
    Tracks explicitTracks(directory.filePath("explicit-bad"));
    explicitTracks.setShown(explicitTracks.rowForFile("explicit.gpx"), true);
    QCOMPARE(explicitTracks.visibleSegments().first().routeInfo.size(), 2);
    const auto style = MapStyles::bundled()->getResolvedStyleByName(QStringLiteral("default"));
    QVERIFY(style);
    const auto first = RouteInfoClassifier::classify(style, style, "routeInfo_surface", segments.first().routeInfo[0].tags, false);
    const auto second = RouteInfoClassifier::classify(style, style, "routeInfo_surface", segments.first().routeInfo[1].tags, false);
    QVERIFY(first && second);
    QVERIFY(first->color && second->color && first->color != second->color);
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 800},
                                 {QStringLiteral("tracks"), QVariant::fromValue(&tracks)}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    if (window && qEnvironmentVariableIsSet("OSMLIN_TEST_MAXIMIZED"))
        window->showMaximized();
    QVERIFY(window && QTest::qWaitForWindowActive(window));
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    map->restoreMaps({QUrl::fromLocalFile(QStringLiteral(OSMLIN_TEST_MAP))}, {0, 0}, 16);
    QTRY_VERIFY(map->mapAvailable());
    QTRY_VERIFY(showsTrack(mapImage(window), first->color));
    QTRY_VERIFY(showsTrack(mapImage(window), second->color));
    saveScreenshot(window, QStringLiteral("track-route-info.png"));
    QVERIFY(tracks.setBatchAppearance({"route.gpx"}, {{"visualization", "fixed_height"},
        {"fixedHeight", 500.0}, {"linePosition", "bottom"}, {"wallColor", "altitude"}}));
    const QColor a = QColor::fromRgba(first->color), b = QColor::fromRgba(second->color);
    const auto midpoint = qRgb((a.red() + b.red()) / 2, (a.green() + b.green()) / 2,
                               (a.blue() + b.blue()) / 2);
    QTest::qWait(1500);
    saveScreenshot(window, QStringLiteral("track-route-wall-reproducer.png"));
    QVERIFY(!showsTrack(mapImage(window), midpoint));
    map->restoreTilt(45, 45);
    QVERIFY(tracks.setBatchAppearance({"route.gpx"}, {{"linePosition", "top_bottom"}}));
    QTest::qWait(1500);
    const auto raisedRoute = mapImage(window);
    QVERIFY(tracks.setBatchAppearance({"route.gpx"}, {{"visualization", ""}}));
    QTest::qWait(1500);
    const auto flatRoute = mapImage(window);
    QVERIFY(raisedRoute != flatRoute);
    QVERIFY(tracks.setBatchAppearance({"route.gpx"}, {{"visualization", "fixed_height"}}));
    QTest::qWait(1500);
    saveScreenshot(window, QStringLiteral("track-route-raised-wall.png"));
    QVERIFY(tracks.setBatchAppearance({"route.gpx"}, {{"wallColor", "upward_gradient"}}));
    QTest::qWait(1500);
    const auto gradientWall = mapImage(window);
    QVERIFY(gradientWall != raisedRoute);
    saveScreenshot(window, QStringLiteral("track-route-gradient-wall.png"));
    map->restoreTilt(0, 0);
    QVERIFY(tracks.setBatchAppearance({"route.gpx"}, {{"visualization", ""}, {"wallColor", "none"}}));
    const auto customPath = directory.filePath("route-style.render.xml");
    QVERIFY(MapDownloadFixtures::writeFile(customPath, R"(<renderingStyle name="Route style" depends="default">
      <renderingAttribute name="routeInfo_surface">
        <case additional="surface=gravel" attrColorValue="#1122dd" attrStringValue="custom_gravel"/>
        <case additional="surface=asphalt" attrColorValue="#dd2211" attrStringValue="custom_asphalt"/>
      </renderingAttribute></renderingStyle>)"));
    map->setMapStyleDirectory(directory.filePath("styles"));
    const auto customId = map->importMapStyle(QUrl::fromLocalFile(customPath));
    QVERIFY(!customId.isEmpty());
    QVERIFY(map->setMapAppearance(customId, 100, 100));
    QTRY_VERIFY(showsTrack(mapImage(window), 0xff1122dd));
    QTRY_VERIFY(showsTrack(mapImage(window), 0xffdd2211));
    saveScreenshot(window, QStringLiteral("track-route-custom-style.png"));
    QVERIFY(map->setMapAppearance(QStringLiteral("default"), 100, 100));
    QTRY_VERIFY(showsTrack(mapImage(window), first->color));
    QTRY_VERIFY(showsTrack(mapImage(window), second->color));
    const auto rasterStylePath = directory.filePath("raster-route.render.xml");
    QVERIFY(MapDownloadFixtures::writeFile(rasterStylePath, R"(<renderingStyle name="Raster route" depends="default">
      <renderingProperty attr="routeTestOption" type="boolean" category="details"/>
      <renderingProperty attr="showCycleRoutes" type="boolean" category="routes"/>
      <renderingAttribute name="routeInfo_surface">
        <case additional="surface=gravel" showCycleRoutes="true" attrColorValue="#22dd11" attrStringValue="cycling"/>
        <case additional="surface=gravel" routeTestOption="true" attrColorValue="#1122dd" attrStringValue="enabled"/>
        <case additional="surface=gravel" attrColorValue="#dd2211" attrStringValue="disabled"/>
      </renderingAttribute></renderingStyle>)"));
    const auto rasterStyle = map->importMapStyle(QUrl::fromLocalFile(rasterStylePath));
    QVERIFY(!rasterStyle.isEmpty());
    QVERIFY(map->setMapAppearance(rasterStyle, 100, 100));
    map->setMapSource(MapView::OsmAndHd);
    QTRY_VERIFY(showsTrack(mapImage(window), 0xffdd2211));
    QVERIFY(map->setRenderAttribute(QStringLiteral("routeTestOption"), QStringLiteral("true")));
    QTRY_VERIFY(showsTrack(mapImage(window), 0xff1122dd));
    QVERIFY(map->setRouteLayerEnabled(QStringLiteral("showCycleRoutes"), true));
    QTRY_VERIFY(showsTrack(mapImage(window), 0xff22dd11));
    map->setMapSource(MapView::OfflineVector);
    QVERIFY(map->setMapAppearance(QStringLiteral("default"), 100, 100));
    QVERIFY(legacy.setBatchAppearance({"legacy.gpx"}, {{"coloring", "routeInfo_smoothness"}}));
    const auto legacyFirst = RouteInfoClassifier::classify(style, style, "routeInfo_smoothness", legacy.visibleSegments().first().routeInfo[0].tags, false);
    const auto legacySecond = RouteInfoClassifier::classify(style, style, "routeInfo_smoothness", legacy.visibleSegments().first().routeInfo[1].tags, false);
    QVERIFY(legacyFirst && legacySecond && legacyFirst->color && legacySecond->color);
    map->setTracks(&legacy);
    QTRY_VERIFY(showsTrack(mapImage(window), legacyFirst->color));
    QTRY_VERIFY(showsTrack(mapImage(window), legacySecond->color));
    saveScreenshot(window, QStringLiteral("track-route-missing-start.png"));
    QByteArray duplicate = gpx;
    duplicate.replace("<trkpt lat=\"0\" lon=\"0\"/><trkpt lat=\"0\" lon=\"0.004\"/>",
                      "<trkpt lat=\"0\" lon=\"0\"/><trkpt lat=\"0\" lon=\"0\"/><trkpt lat=\"0\" lon=\"0.004\"/>");
    duplicate.replace("startTrkptIdx=\"1\" length=\"2\"", "startTrkptIdx=\"2\" length=\"2\"");
    QVERIFY(QDir().mkpath(directory.filePath("duplicates")));
    QVERIFY(MapDownloadFixtures::writeFile(directory.filePath("duplicates/duplicate.gpx"), duplicate));
    Tracks duplicates(directory.filePath("duplicates"));
    duplicates.setShown(duplicates.rowForFile("duplicate.gpx"), true);
    map->setTracks(&duplicates);
    QTRY_VERIFY(showsTrack(mapImage(window), first->color));
    QTRY_VERIFY(showsTrack(mapImage(window), second->color));
    saveScreenshot(window, QStringLiteral("track-route-duplicate-boundary.png"));
    // Build separate segment metadata rather than sharing a route table.
    const QByteArray joined = R"(<gpx version="1.1" creator="OsmAndRouterV2" xmlns="http://www.topografix.com/GPX/1/1" xmlns:osmand="https://osmand.net"><extensions><osmand:coloring_type>route_info_surface</osmand:coloring_type><osmand:width>bold</osmand:width></extensions><trk>
      <trkseg><trkpt lat="0" lon="-0.004"/><trkpt lat="0" lon="0"/><extensions><osmand:route><osmand:segment startTrkptIdx="0" length="2" types="0,1"/></osmand:route><osmand:types><osmand:type t="highway" v="path"/><osmand:type t="surface" v="gravel"/></osmand:types></extensions></trkseg>
      <trkseg><trkpt lat="0" lon="0"/><trkpt lat="0" lon="0.004"/><extensions><osmand:route><osmand:segment startTrkptIdx="0" length="2" types="0,1"/></osmand:route><osmand:types><osmand:type t="highway" v="path"/><osmand:type t="surface" v="asphalt"/></osmand:types></extensions></trkseg></trk></gpx>)";
    QVERIFY(QDir().mkpath(directory.filePath("joined")));
    QVERIFY(MapDownloadFixtures::writeFile(directory.filePath("joined/joined.gpx"), joined));
    Tracks joinedTracks(directory.filePath("joined"));
    const int joinedRow = joinedTracks.rowForFile("joined.gpx");
    QVERIFY(joinedRow >= 0);
    QVERIFY(joinedTracks.setShown(joinedRow, true));
    QVERIFY(joinedTracks.setJoinSegments(joinedRow, true));
    QCOMPARE(joinedTracks.visibleSegments().size(), 1);
    const auto joinedSegment = joinedTracks.visibleSegments().first();
    QCOMPARE(joinedSegment.routeInfo.size(), 2);
    QCOMPARE(joinedSegment.originalFirstIndices, (QList<int>{0, 1, 3}));
    QCOMPARE(joinedSegment.originalIndices, (QList<int>{0, 2, 3}));
    QCOMPARE(joinedSegment.routeInfo[0].firstEdge, 0);
    QCOMPARE(joinedSegment.routeInfo[0].endEdge, 1);
    QCOMPARE(joinedSegment.routeInfo[1].firstEdge, 2);
    QCOMPARE(joinedSegment.routeInfo[1].endEdge, 3);
    // The duplicate edge [1,2] is collapsed: the two visible edges are [0,1]
    // and [2,3], each covered by a different metadata range.
    QVERIFY(joinedTracks.setBatchAppearance({"joined.gpx"}, {{"coloring", ""}, {"color", "#d00d0d"}}));
    map->setTracks(&joinedTracks);
    QTRY_VERIFY(showsTrack(mapImage(window), 0xffd00d0d));
    QVERIFY(joinedTracks.setBatchAppearance({"joined.gpx"}, {{"coloring", "routeInfo_surface"}}));
    QTRY_VERIFY(showsTrack(mapImage(window), first->color));
    QTRY_VERIFY(showsTrack(mapImage(window), second->color));
    saveScreenshot(window, QStringLiteral("track-route-joined.png"));
    Tracks joinedReopened(directory.filePath("joined"));
    QCOMPARE(joinedReopened.visibleSegments().first().routeInfo.size(), 2);
    QByteArray separated = joined;
    separated.replace("<trkseg><trkpt lat=\"0\" lon=\"0\"/><trkpt lat=\"0\" lon=\"0.004\"/>",
                      "<trkseg><trkpt lat=\"0\" lon=\"0.001\"/><trkpt lat=\"0\" lon=\"0.004\"/>");
    QVERIFY(QDir().mkpath(directory.filePath("joined-gap")));
    QVERIFY(MapDownloadFixtures::writeFile(directory.filePath("joined-gap/gap.gpx"), separated));
    Tracks joinedGap(directory.filePath("joined-gap"));
    const int gapRow = joinedGap.rowForFile("gap.gpx");
    QVERIFY(joinedGap.setJoinSegments(gapRow, true));
    QVERIFY(joinedGap.visibleSegments().first().routeInfo.isEmpty());
    QByteArray extended = gpx;
    extended.replace("<trkpt lat=\"0\" lon=\"-0.004\"/>",
                     "<trkpt lat=\"0\" lon=\"-0.006\"/><trkpt lat=\"0\" lon=\"-0.004\"/>");
    extended.replace("<trkpt lat=\"0\" lon=\"0.004\"/>",
                     "<trkpt lat=\"0\" lon=\"0.004\"/><trkpt lat=\"0\" lon=\"0.006\"/>");
    extended.replace("startTrkptIdx=\"0\" length=\"2\"", "startTrkptIdx=\"1\" length=\"2\"");
    extended.replace("startTrkptIdx=\"1\" length=\"2\" types=\"4", "startTrkptIdx=\"2\" length=\"2\" types=\"4");
    QVERIFY(QDir().mkpath(directory.filePath("extended")));
    QVERIFY(MapDownloadFixtures::writeFile(directory.filePath("extended/extended.gpx"), extended));
    Tracks extendedTracks(directory.filePath("extended"));
    extendedTracks.setShown(extendedTracks.rowForFile("extended.gpx"), true);
    map->restoreMaps({QUrl::fromLocalFile(QStringLiteral(OSMLIN_TEST_MAP))}, {0, 0}, 15);
    map->setTracks(&extendedTracks);
    QTRY_VERIFY(showsTrack(mapImage(window), first->color));
    QTRY_VERIFY(showsTrack(mapImage(window), second->color));
    saveScreenshot(window, QStringLiteral("track-route-extended-ends.png"));
    QByteArray gap = gpx;
    gap.replace("<trkpt lat=\"0\" lon=\"0\"/><trkpt lat=\"0\" lon=\"0.004\"/>",
                "<trkpt lat=\"0\" lon=\"-0.001\"/><trkpt lat=\"0\" lon=\"0.001\"/><trkpt lat=\"0\" lon=\"0.004\"/>");
    gap.replace("startTrkptIdx=\"1\" length=\"2\" types=\"4", "startTrkptIdx=\"2\" length=\"2\" types=\"4");
    QVERIFY(QDir().mkpath(directory.filePath("gap")));
    QVERIFY(MapDownloadFixtures::writeFile(directory.filePath("gap/gap.gpx"), gap));
    Tracks gapTracks(directory.filePath("gap"));
    gapTracks.setShown(gapTracks.rowForFile("gap.gpx"), true);
    QVERIFY(gapTracks.setBatchAppearance({"gap.gpx"}, {{"color", "#d00d0d"}}));
    map->setTracks(&gapTracks);
    QTRY_VERIFY(showsTrack(mapImage(window), 0xffd00d0d));
    QTRY_VERIFY(!showsTrack(mapImage(window), first->color));
    QTRY_VERIFY(!showsTrack(mapImage(window), second->color));
    saveScreenshot(window, QStringLiteral("track-route-internal-gap.png"));
    map->restoreMaps({QUrl::fromLocalFile(QStringLiteral(OSMLIN_TEST_MAP))}, {0, 0}, 16);
    map->setTracks(&tracks);
    QVERIFY(tracks.setBatchAppearance({"route.gpx"}, {{"coloring", "routeInfo_smoothness"}}));
    const auto smooth = RouteInfoClassifier::classify(style, style, "routeInfo_smoothness",
                                                        segments.first().routeInfo[0].tags, false);
    QVERIFY(smooth && smooth->color);
    const auto secondSmooth = RouteInfoClassifier::classify(style, style, "routeInfo_smoothness",
                                                              segments.first().routeInfo[1].tags, false);
    QVERIFY(secondSmooth && secondSmooth->color && secondSmooth->color != smooth->color);
    QTRY_VERIFY(showsTrack(mapImage(window), smooth->color));
    QTRY_VERIFY(showsTrack(mapImage(window), secondSmooth->color));
    saveScreenshot(window, QStringLiteral("track-route-smoothness.png"));
    QByteArray unknown = gpx;
    unknown.replace("v=\"bad\"", "v=\"not_known\"");
    QVERIFY(QDir().mkpath(directory.filePath("unknown")));
    QVERIFY(MapDownloadFixtures::writeFile(directory.filePath("unknown/unknown.gpx"), unknown));
    Tracks unknownTracks(directory.filePath("unknown"));
    QVERIFY(unknownTracks.setBatchAppearance({"unknown.gpx"}, {{"coloring", "routeInfo_smoothness"}}));
    unknownTracks.setShown(unknownTracks.rowForFile("unknown.gpx"), true);
    map->setTracks(&unknownTracks);
    QTRY_VERIFY(showsTrack(mapImage(window), smooth->color));
    QTRY_VERIFY(showsTrack(mapImage(window), 0xffc8c8c8));
    saveScreenshot(window, QStringLiteral("track-route-unknown-smoothness.png"));
    map->setTracks(&tracks);
    QVERIFY(tracks.setBatchAppearance({"route.gpx"}, {{"coloring", "routeInfo_roadClass"}}));
    const auto road = RouteInfoClassifier::classify(style, style, "routeInfo_roadClass",
                                                      segments.first().routeInfo[0].tags, false);
    QVERIFY(road && road->color);
    const auto secondRoad = RouteInfoClassifier::classify(style, style, "routeInfo_roadClass",
                                                            segments.first().routeInfo[1].tags, false);
    QVERIFY(secondRoad && secondRoad->color && secondRoad->color != road->color);
    QTRY_VERIFY(showsTrack(mapImage(window), road->color));
    QTRY_VERIFY(showsTrack(mapImage(window), secondRoad->color));
    saveScreenshot(window, QStringLiteral("track-route-road-type.png"));
    QVERIFY(tracks.setBatchAppearance({"route.gpx"}, {{"coloring", "routeInfo_tracktype"}}));
    const auto firm = RouteInfoClassifier::classify(style, style, "routeInfo_tracktype",
                                                     segments.first().routeInfo[0].tags, false);
    const auto soft = RouteInfoClassifier::classify(style, style, "routeInfo_tracktype",
                                                     segments.first().routeInfo[1].tags, false);
    QVERIFY(firm && soft && firm->color && soft->color && firm->color != soft->color);
    QTRY_VERIFY(showsTrack(mapImage(window), firm->color));
    QTRY_VERIFY(showsTrack(mapImage(window), soft->color));
    saveScreenshot(window, QStringLiteral("track-route-firmness.png"));
    QVERIFY(tracks.setBatchAppearance({"route.gpx"}, {{"coloring", "routeInfo_winter_ice_road"}}));
    const auto winter = RouteInfoClassifier::classify(style, style, "routeInfo_winter_ice_road",
                                                       segments.first().routeInfo[0].tags, false);
    const auto ice = RouteInfoClassifier::classify(style, style, "routeInfo_winter_ice_road",
                                                    segments.first().routeInfo[1].tags, false);
    QVERIFY(winter && ice && winter->color && ice->color && winter->color != ice->color);
    const auto hasDistinctWinterEdges = [&] {
        const QImage image = mapImage(window);
        int winterPixels = 0, icePixels = 0;
        for (int y = 0; y < image.height(); ++y)
            for (int x = 0; x < image.width(); ++x) {
                const auto pixel = image.pixel(x, y);
                if (qBlue(pixel) > 245 && qBlue(pixel) - qRed(pixel) > 20) {
                    if (qAbs(qRed(pixel) - qGreen(pixel)) < 12)
                        ++winterPixels;
                    else if (qGreen(pixel) - qRed(pixel) > 20)
                        ++icePixels;
                }
            }
        return winterPixels >= 30 && icePixels >= 30;
    };
    QTRY_VERIFY(hasDistinctWinterEdges());
    saveScreenshot(window, QStringLiteral("track-route-winter-ice.png"));
}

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
    engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 800},
                                 {QStringLiteral("tracks"), QVariant::fromValue(&tracks)}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    if (window && qEnvironmentVariableIsSet("OSMLIN_TEST_MAXIMIZED"))
        window->showMaximized();
    QVERIFY(window && QTest::qWaitForWindowActive(window));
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
    tracks.setShown(row, true);
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 800},
                                 {QStringLiteral("tracks"), QVariant::fromValue(&tracks)}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    if (window && qEnvironmentVariableIsSet("OSMLIN_TEST_MAXIMIZED"))
        window->showMaximized();
    QVERIFY(window && QTest::qWaitForWindowActive(window));
    auto *action = window->findChild<QObject *>(QStringLiteral("tracksAction"));
    QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
    auto *touch = QTest::createTouchDevice();
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    const auto tap = [&](QQuickItem *control) {
        QVERIFY(control && control->isVisible());
        const auto point = sceneCenter(control);
        QVERIFY(window->contentItem()->contains(point));
        QTest::touchEvent(window, touch).press(0, point, window);
        QTest::touchEvent(window, touch).release(0, point, window);
    };
    QTRY_VERIFY(item("trackEntry") && item("trackEntry")->isVisible());
    waitForLayers(window);
    tap(item("trackEntry"));
    QTRY_VERIFY(item("trackAppearance") && item("trackAppearance")->isVisible());
    waitForLayers(window);
    tap(item("trackAppearance"));
    QTRY_VERIFY(item("trackAppearanceScroll") && item("trackAppearanceScroll")->isVisible());
    auto *scroll = item("trackAppearanceScroll");
    auto *flick = scroll->property("contentItem").value<QQuickItem *>();
    QVERIFY(flick);
    const auto reveal = [&](QQuickItem *control) {
        QVERIFY(control);
        for (int attempt = 0; attempt < 5; ++attempt) {
            if (control->isVisible() && scroll->contains(scroll->mapFromScene(sceneCenter(control))))
                return;
            const bool above = scroll->mapFromScene(sceneCenter(control)).y() < 0;
            const auto start = scroll->mapToScene({scroll->width() - 45, above ? 35.0 : scroll->height() - 35}).toPoint();
            const auto end = scroll->mapToScene({scroll->width() - 45, above ? scroll->height() - 35 : 35.0}).toPoint();
            QVERIFY(window->contentItem()->contains(start) && window->contentItem()->contains(end));
            QTest::touchEvent(window, touch).press(0, start, window);
            QTest::touchEvent(window, touch).move(0, end, window);
            QTest::touchEvent(window, touch).release(0, end, window);
            QVERIFY(QTest::qWaitFor([&] { return !flick->property("moving").toBool(); }, 5000));
        }
        QVERIFY(control->isVisible() && scroll->contains(scroll->mapFromScene(sceneCenter(control))));
    };
    auto *visualization = item("track3dVisualization");
    QVERIFY(visualization);
    reveal(visualization);
    tap(visualization);
    QTRY_VERIFY(item("track3dVisualization-altitude") && item("track3dVisualization-altitude")->isVisible());
    tap(item("track3dVisualization-altitude"));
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
    reveal(line);
    auto *popup = line->property("popup").value<QObject *>();
    QVERIFY(popup);
    tap(line);
    QTRY_VERIFY(popup->property("visible").toBool());
    auto *choices = popup->property("contentItem").value<QQuickItem *>();
    QVERIFY(choices);
    QQuickItem *bottom = nullptr;
    QTRY_VERIFY(QMetaObject::invokeMethod(choices, "itemAtIndex", Q_RETURN_ARG(QQuickItem *, bottom), Q_ARG(int, 1)) && bottom);
    QCOMPARE(bottom->property("text").toString(), QStringLiteral("Line: Bottom"));
    QTRY_VERIFY(bottom->isVisible() && choices->contains(choices->mapFromScene(sceneCenter(bottom))));
    tap(bottom);
    QTRY_COMPARE(line->property("currentValue").toString(), QStringLiteral("bottom"));
    reveal(visualization);
    tap(visualization);
    QTRY_VERIFY(item("track3dVisualization-") && item("track3dVisualization-")->isVisible());
    tap(item("track3dVisualization-"));
    QTRY_COMPARE(visualization->property("currentValue").toString(), QString());
    QTRY_VERIFY(!line->isVisible());
    QCOMPARE(line->property("currentValue").toString(), QStringLiteral("bottom"));
    tap(visualization);
    QTRY_VERIFY(item("track3dVisualization-altitude") && item("track3dVisualization-altitude")->isVisible());
    tap(item("track3dVisualization-altitude"));
    QTRY_COMPARE(visualization->property("currentValue").toString(), QStringLiteral("altitude"));
    QTRY_VERIFY(line->isVisible());
    QCOMPARE(line->property("currentValue").toString(), QStringLiteral("bottom"));
    reveal(line);
    saveScreenshot(window, QStringLiteral("phone-track-3d-bottom-retained.png"));
    auto *save = item("saveTrackAppearance");
    QVERIFY(save);
    reveal(save);
    tap(save);
    QTRY_COMPARE(tracks.appearance(row).value("visualization").toString(), QStringLiteral("altitude"));
    QTRY_COMPARE(tracks.appearance(row).value("linePosition").toString(), QStringLiteral("bottom"));
    Tracks reopened(path);
    const int reopenedRow = reopened.rowForFile("route.gpx");
    QVERIFY(reopenedRow >= 0);
    QCOMPARE(reopened.appearance(reopenedRow).value("visualization").toString(), QStringLiteral("altitude"));
    QCOMPARE(reopened.appearance(reopenedRow).value("linePosition").toString(), QStringLiteral("bottom"));
    tap(item("trackAppearance"));
    QTRY_VERIFY(scroll->isVisible());
    reveal(visualization);
    tap(visualization);
    QTRY_VERIFY(item("track3dVisualization-") && item("track3dVisualization-")->isVisible());
    tap(item("track3dVisualization-"));
    QTRY_COMPARE(visualization->property("currentValue").toString(), QString());
    QTRY_VERIFY(!line->isVisible());
    reveal(save);
    tap(save);
    QTRY_COMPARE(tracks.appearance(row).value("visualization").toString(), QString());
    QCOMPARE(tracks.appearance(row).value("linePosition").toString(), QStringLiteral("bottom"));
    Tracks inactive(path);
    const int inactiveRow = inactive.rowForFile("route.gpx");
    QVERIFY(inactiveRow >= 0);
    QCOMPARE(inactive.appearance(inactiveRow).value("visualization").toString(), QString());
    QCOMPARE(inactive.appearance(inactiveRow).value("linePosition").toString(), QStringLiteral("bottom"));
    tap(item("trackAppearance"));
    QTRY_VERIFY(scroll->isVisible());
    reveal(visualization);
    tap(visualization);
    QTRY_VERIFY(item("track3dVisualization-altitude") && item("track3dVisualization-altitude")->isVisible());
    tap(item("track3dVisualization-altitude"));
    QTRY_VERIFY(line->isVisible());
    QCOMPARE(line->property("currentValue").toString(), QStringLiteral("bottom"));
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
    engine.setInitialProperties({{"width", 390}, {"height", 720}, {"tracks", QVariant::fromValue(&tracks)}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    if (window && qEnvironmentVariableIsSet("OSMLIN_TEST_MAXIMIZED"))
        window->showMaximized();
    QVERIFY(window && QTest::qWaitForWindowActive(window));
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    map->restoreMaps({QUrl::fromLocalFile(QStringLiteral(OSMLIN_TEST_MAP))}, {0, 0}, 16);
    QTRY_VERIFY(map->mapAvailable());
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    const auto trigger = [window](const char *name) {
        auto *action = window->findChild<QObject *>(QString::fromLatin1(name));
        QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
    };
    auto *touch = QTest::createTouchDevice();
    const auto tap = [window, touch](const QPoint &position) {
        QTest::touchEvent(window, touch).press(0, position, window);
        QTest::touchEvent(window, touch).release(0, position, window);
    };
    trigger("tracksAction");
    waitForLayers(window);
    trigger("selectTracksAction");
    QTRY_VERIFY(item("selectAllTracks") && item("selectAllTracks")->isVisible());
    window->grabWindow();
    tap(sceneCenter(item("selectAllTracks")));
    QTRY_COMPARE(item("tracksPage")->property("selectionCount").toInt(), 2);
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

void MapViewTest::selectsRouteSurfaceWithTouch()
{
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
    tracks.setShown(row, true);
    QVERIFY(!tracks.setBatchAppearance({"route.gpx"}, {{"coloring", "routeInfo_nonexistent"}}));
    QVERIFY(tracks.appearance(row).value("coloring").toString().isEmpty());
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 800},
                                 {QStringLiteral("tracks"), QVariant::fromValue(&tracks)}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    if (window && qEnvironmentVariableIsSet("OSMLIN_TEST_MAXIMIZED"))
        window->showMaximized();
    QVERIFY(window && QTest::qWaitForWindowActive(window));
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
    const auto tap = [&](const QPoint &position) {
        QVERIFY(QRect(QPoint(), window->size()).contains(position));
        QTest::touchEvent(window, touch).press(0, position, window);
        QTest::touchEvent(window, touch).release(0, position, window);
    };
    QTRY_VERIFY(item("trackEntry") && item("trackEntry")->isVisible());
    waitForLayers(window);
    tap(item("trackEntry")->mapToScene(QPointF(40, item("trackEntry")->height() / 2)).toPoint());
    QTRY_VERIFY(item("trackAppearance") && item("trackAppearance")->isVisible());
    waitForLayers(window);
    tap(sceneCenter(item("trackAppearance")));
    QTRY_VERIFY(item("trackColoring") && item("trackColoring")->isVisible());
    tap(sceneCenter(item("trackColoring")));
    QTRY_VERIFY(item("trackColoring-routeInfo_surface") && item("trackColoring-routeInfo_surface")->isVisible());
    tap(sceneCenter(item("trackColoring-routeInfo_surface")));
    QTRY_COMPARE(item("trackColoring")->property("currentValue").toString(), QStringLiteral("routeInfo_surface"));
    saveScreenshot(window, QStringLiteral("track-route-surface-choice.png"));
    tap(sceneCenter(item("trackColoring")));
    QTRY_VERIFY(item("trackColoring-routeInfo_roadClass") && item("trackColoring-routeInfo_roadClass")->isVisible());
    tap(sceneCenter(item("trackColoring-routeInfo_roadClass")));
    QTRY_COMPARE(item("trackColoring")->property("currentValue").toString(), QStringLiteral("routeInfo_roadClass"));
    saveScreenshot(window, QStringLiteral("track-route-road-type-choice.png"));
    tap(sceneCenter(item("trackColoring")));
    QTRY_VERIFY(item("trackColoring-routeInfo_smoothness") && item("trackColoring-routeInfo_smoothness")->isVisible());
    tap(sceneCenter(item("trackColoring-routeInfo_smoothness")));
    QTRY_COMPARE(item("trackColoring")->property("currentValue").toString(), QStringLiteral("routeInfo_smoothness"));
    tap(sceneCenter(item("trackColoring")));
    QTRY_VERIFY(item("trackColoring-routeInfo_tracktype") && item("trackColoring-routeInfo_tracktype")->isVisible());
    tap(sceneCenter(item("trackColoring-routeInfo_tracktype")));
    QTRY_COMPARE(item("trackColoring")->property("currentValue").toString(), QStringLiteral("routeInfo_tracktype"));
    tap(sceneCenter(item("trackColoring")));
    QTRY_VERIFY(item("trackColoring-routeInfo_winter_ice_road") && item("trackColoring-routeInfo_winter_ice_road")->isVisible());
    tap(sceneCenter(item("trackColoring-routeInfo_winter_ice_road")));
    QTRY_COMPARE(item("trackColoring")->property("currentValue").toString(), QStringLiteral("routeInfo_winter_ice_road"));
    tap(sceneCenter(item("trackColoring")));
    QTRY_VERIFY(item("trackColoring-routeInfo_roadClass") && item("trackColoring-routeInfo_roadClass")->isVisible());
    tap(sceneCenter(item("trackColoring-routeInfo_roadClass")));
    auto *scroll = item("trackAppearanceScroll");
    QVERIFY(scroll);
    auto *flick = scroll->property("contentItem").value<QQuickItem *>();
    QVERIFY(flick);
    flick->setProperty("contentY", flick->property("contentHeight").toReal() - flick->height());
    QTRY_VERIFY(item("saveTrackAppearance") && item("saveTrackAppearance")->isVisible());
    tap(sceneCenter(item("saveTrackAppearance")));
    QTRY_COMPARE(tracks.appearance(row).value("coloring").toString(), QStringLiteral("routeInfo_roadClass"));
    Tracks reopened(directory.filePath("tracks"));
    QCOMPARE(reopened.appearance(reopened.rowForFile("route.gpx")).value("coloring").toString(), QStringLiteral("routeInfo_roadClass"));
    QCOMPARE(reopened.visibleSegments().first().routeInfoAttribute, QStringLiteral("routeInfo_roadClass"));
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
    tracks.setShown(row, true);
    QVERIFY(tracks.setGradientAppearance(row, {}, "bold", "elevation"));
    QVERIFY(tracks.setBatchAppearance({"elevation.gpx"}, {{"gradientPalette", "initial"}}));
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 800},
                                 {QStringLiteral("tracks"), QVariant::fromValue(&tracks)}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    if (window && qEnvironmentVariableIsSet("OSMLIN_TEST_MAXIMIZED"))
        window->showMaximized();
    QVERIFY(window && QTest::qWaitForWindowActive(window));
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    map->restoreMaps({QUrl::fromLocalFile(QStringLiteral(OSMLIN_TEST_MAP))}, {0.002, 0}, 16);
    QTRY_VERIFY(map->mapAvailable());
    saveScreenshot(window, QStringLiteral("track-palette-before-initial.png"));
    QTRY_VERIFY(showsTrack(mapImage(window), 0xffff00ff));
    saveScreenshot(window, QStringLiteral("track-palette-before.png"));
    QVERIFY(!showsTrack(mapImage(window), 0xff0000ff));
    auto *action = window->findChild<QObject *>(QStringLiteral("tracksAction"));
    QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
    auto *touch = QTest::createTouchDevice();
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    const auto tap = [&](const QPoint &position) {
        QVERIFY(QRect(QPoint(), window->size()).contains(position));
        QTest::touchEvent(window, touch).press(0, position, window);
        QTest::touchEvent(window, touch).release(0, position, window);
    };
    QTRY_VERIFY(item("trackEntry") && item("trackEntry")->isVisible());
    waitForLayers(window);
    tap(item("trackEntry")->mapToScene(QPointF(40, item("trackEntry")->height() / 2)).toPoint());
    QTRY_VERIFY(item("trackAppearance") && item("trackAppearance")->isVisible());
    waitForLayers(window);
    tap(sceneCenter(item("trackAppearance")));
    QTRY_VERIFY(item("trackColoring") && item("trackColoring")->isVisible());
    tap(sceneCenter(item("trackColoring")));
    QTRY_VERIFY(item("trackColoring-elevation") && item("trackColoring-elevation")->isVisible());
    tap(sceneCenter(item("trackColoring-elevation")));
    QTRY_COMPARE(item("trackColoring")->property("currentValue").toString(), QStringLiteral("elevation"));
    auto *palette = item("trackGradientPalette");
    QTRY_VERIFY(palette && palette->isVisible());
    auto *accessiblePalette = QAccessible::queryAccessibleInterface(palette);
    QVERIFY(accessiblePalette);
    QCOMPARE(accessiblePalette->role(), QAccessible::ComboBox);
    QCOMPARE(accessiblePalette->text(QAccessible::Name), QStringLiteral("Track gradient palette"));
    tap(sceneCenter(palette));
    QTRY_VERIFY(item("trackGradientPalette-test") && item("trackGradientPalette-test")->isVisible());
    tap(sceneCenter(item("trackGradientPalette-test")));
    QTRY_COMPARE(palette->property("currentValue").toString(), QStringLiteral("test"));
    saveScreenshot(window, QStringLiteral("phone-track-color-by-elevation.png"));
    QTRY_VERIFY(item("saveTrackAppearance") && item("saveTrackAppearance")->isVisible());
    auto *appearanceScroll = item("trackAppearanceScroll");
    QVERIFY(appearanceScroll);
    auto *appearanceFlick = appearanceScroll->property("contentItem").value<QQuickItem *>();
    QVERIFY(appearanceFlick);
    const QPoint start = appearanceScroll->mapToScene({appearanceScroll->width() * .5, appearanceScroll->height() - 40}).toPoint();
    const QPoint end = start - QPoint(0, 250);
    QTest::touchEvent(window, touch).press(0, start, window);
    QTest::touchEvent(window, touch).move(0, end, window);
    QTest::touchEvent(window, touch).release(0, end, window);
    const auto reveal = [&](const char *name) {
        auto *control = item(name);
        QVERIFY(control);
        auto *content = appearanceFlick->property("contentItem").value<QQuickItem *>();
        QVERIFY(content);
        const auto center = control->mapToItem(content, QPointF(control->width() / 2, control->height() / 2));
        const auto origin = appearanceFlick->property("originY").toReal();
        const auto maximum = qMax(origin, origin + appearanceFlick->property("contentHeight").toReal() - appearanceFlick->height());
        appearanceFlick->setProperty("contentY", qBound(origin, center.y() - appearanceFlick->height() / 2, maximum));
        QTRY_VERIFY(control->isVisible() && appearanceFlick->contains(control->mapToItem(appearanceFlick, QPointF(control->width() / 2, control->height() / 2))));
    };
    reveal("saveTrackAppearance");
    appearanceFlick->setProperty("contentY", appearanceFlick->property("contentHeight").toReal() - appearanceFlick->height());
    QTRY_VERIFY(window->contentItem()->contains(sceneCenter(item("saveTrackAppearance"))));
    tap(sceneCenter(item("saveTrackAppearance")));
    QTRY_COMPARE(tracks.appearance(row).value("coloring").toString(), QStringLiteral("elevation"));
    QCOMPARE(tracks.visibleSegments().first().colors.size(), 2);
    QCOMPARE(tracks.appearance(row).value("gradientPalette").toString(), QStringLiteral("test"));
    QCOMPARE(tracks.visibleSegments().first().colors, (QList<quint32>{0xff0000ff, 0xff0000ff}));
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
    if (item("tracksPage") && item("tracksPage")->isVisible()) {
        QVERIFY(QMetaObject::invokeMethod(item("tracksPage"), "closeRequested"));
        waitForLayers(window);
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
    QVERIFY(!tracks.setBatchAppearance({"one.gpx", "missing.gpx"}, {{"width", "thin"}}));
    QCOMPARE(changed.size(), 1);
    QCOMPARE(tracks.appearance(one).value("width").toString(), QStringLiteral("bold"));
    QCOMPARE(tracks.appearance(two).value("width").toString(), QStringLiteral("bold"));
}

void MapViewTest::speedGradientPersistence()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QByteArray gpx = "<gpx version=\"1.1\"><trk><trkseg>"
        "<trkpt lat=\"56\" lon=\"24\"><time>2020-01-01T00:00:00Z</time></trkpt>"
        "<trkpt lat=\"56\" lon=\"24.001\"><time>2020-01-01T00:00:10Z</time></trkpt>"
        "<trkpt lat=\"56\" lon=\"24.003\"><time>2020-01-01T00:00:20Z</time></trkpt>"
        "</trkseg></trk></gpx>";
    QVERIFY(MapDownloadFixtures::writeFile(directory.filePath("speed.gpx"), gpx));
    Tracks tracks(directory.path());
    const int row = tracks.rowForFile("speed.gpx");
    QVERIFY(row >= 0);
    tracks.setShown(row, true);
    QVERIFY(!tracks.setGradientAppearance(row, {}, {}, "invalid"));
    QVERIFY(tracks.setGradientAppearance(row, "#d00d0d", "bold", "speed"));
    const auto segments = tracks.visibleSegments();
    QCOMPARE(segments.size(), 1);
    QCOMPARE(segments.first().colors.size(), segments.first().points.size());
    QCOMPARE(segments.first().colors.first(), quint32(0xffc8c8c8));
    QCOMPARE(segments.first().colors.last(), quint32(0xfff3374d));
    Tracks reopened(directory.path());
    const int restored = reopened.rowForFile("speed.gpx");
    QCOMPARE(reopened.appearance(restored).value("coloring").toString(), QStringLiteral("speed"));
    QCOMPARE(reopened.visibleSegments().first().colors, segments.first().colors);
    QVERIFY(!reopened.setBatchAppearance({"speed.gpx", "missing.gpx"}, {{"width", "thin"}}));
    QCOMPARE(reopened.appearance(restored).value("width").toString(), QStringLiteral("bold"));
    QVERIFY(!reopened.setBatchAppearance({"speed.gpx"}, {{"width", "100"}}));
    QVERIFY(!reopened.setBatchAppearance({"speed.gpx"}, {{"showArrows", "true"}}));
    QVERIFY(reopened.setBatchAppearance({"speed.gpx"}, {{"showArrows", true}}));
    QVERIFY(reopened.visibleSegments().first().showArrows);
    QVERIFY(Tracks(directory.path()).visibleSegments().first().showArrows);
    QVERIFY(!reopened.setBatchAppearance({"speed.gpx", "missing.gpx"}, {{"showStartFinish", false}}));
    QVERIFY(reopened.visibleSegments().first().start);
    QVERIFY(reopened.visibleSegments().first().finish);
    QVERIFY(reopened.setBatchAppearance({"speed.gpx"}, {{"showStartFinish", false},
        {"visualization", "speed"}, {"lineStyle", "dashed"}, {"linePosition", "top_bottom"}, {"wallColor", "solid"},
        {"exaggeration", 2.0}, {"fixedHeight", 200.0}}));
    const auto styled = Tracks(directory.path()).visibleSegments().first();
    QVERIFY(!styled.start && !styled.finish);
    QCOMPARE(styled.visualization, QStringLiteral("speed"));
    QCOMPARE(styled.lineStyle, QStringLiteral("dashed"));
    QCOMPARE(styled.linePosition, QStringLiteral("top_bottom"));
    QCOMPARE(styled.wallColor, QStringLiteral("solid"));
    QCOMPARE(styled.exaggeration, 2.0);
    QCOMPARE(styled.fixedHeight, 200.0);
    QVERIFY(!reopened.setBatchAppearance({"speed.gpx"}, {{"visualization", "unknown"}}));
    QVERIFY(!reopened.setBatchAppearance({"speed.gpx"}, {{"fixedHeight", -1}}));
    QVERIFY(!reopened.setBatchAppearance({"speed.gpx"}, {{"split", QVariantMap{{"type", "distance"}, {"interval", -1}}}}));
    QVERIFY(reopened.setBatchAppearance({"speed.gpx"}, {{"split", QVariantMap{{"type", "distance"}, {"interval", 1000}}}}));
    QCOMPARE(Tracks(directory.path()).splitOptions(restored).value("interval").toDouble(), 1000.0);
    QVERIFY(reopened.setBatchAppearance({"speed.gpx", "speed.gpx"}, {{"width", "thin"}}));
    QCOMPARE(reopened.appearance(restored).value("coloring").toString(), QStringLiteral("speed"));
    QCOMPARE(reopened.appearance(restored).value("color").toString(), QStringLiteral("#d00d0d"));
    QCOMPARE(Tracks(directory.path()).appearance(restored).value("width").toString(), QStringLiteral("thin"));
    QVERIFY(reopened.setBatchAppearance({"speed.gpx"}, {{"coloring", ""}}));
    QCOMPARE(reopened.appearance(restored).value("coloring").toString(), QString());
    QVERIFY(reopened.setAppearance(restored, {}, {}));
    QVERIFY(reopened.visibleSegments().first().colors.isEmpty());
    QVERIFY(reopened.visibleSegments().first().showArrows);
    QVERIFY(reopened.setBatchAppearance({"speed.gpx"}, {{"showArrows", false}}));
    QVERIFY(!Tracks(directory.path()).visibleSegments().first().showArrows);
    const auto importedRoot = directory.filePath("imported");
    QVERIFY(QDir().mkpath(importedRoot));
    const QByteArray styledGpx = "<gpx version=\"1.1\" xmlns:custom=\"urn:custom\"><extensions>"
        "<custom:show_arrows>keep</custom:show_arrows><custom:other custom:attr=\"yes\">untouched</custom:other>"
        "<show_arrows>true</show_arrows><coloring_type>altitude</coloring_type>"
        "<show_start_finish>false</show_start_finish><line_3d_visualization_by_type>fixed_height"
        "</line_3d_visualization_by_type><elevation_meters>234</elevation_meters></extensions>"
        "<trk><trkseg><trkpt lat=\"56\" lon=\"24\"/><trkpt lat=\"56\" lon=\"24.1\"/>"
        "</trkseg></trk></gpx>";
    QVERIFY(MapDownloadFixtures::writeFile(importedRoot + "/styled.gpx", styledGpx));
    const QByteArray routeInfoGpx = "<gpx version=\"1.1\"><extensions><coloring_type>route_info_surface</coloring_type></extensions>"
        "<trk><trkseg><trkpt lat=\"0\" lon=\"0\"/><trkpt lat=\"0\" lon=\"0.01\"/></trkseg></trk></gpx>";
    Tracks imported(importedRoot);
    const auto routeInfoRoot = directory.filePath("route-info");
    QVERIFY(QDir().mkpath(routeInfoRoot));
    QVERIFY(MapDownloadFixtures::writeFile(routeInfoRoot + "/route-info.gpx", routeInfoGpx));
    Tracks routeInfoTracks(routeInfoRoot);
    const auto routeInfoRow = routeInfoTracks.rowForFile("route-info.gpx");
    QCOMPARE(routeInfoTracks.appearance(routeInfoRow).value("coloring").toString(), QStringLiteral("routeInfo_surface"));
    QVERIFY(routeInfoTracks.setBatchAppearance({"route-info.gpx"}, {{"width", "thin"}}));
    const auto routeInfoExport = directory.filePath("route-info-export.gpx");
    QVERIFY(routeInfoTracks.exportGpx("route-info.gpx", QUrl::fromLocalFile(routeInfoExport)));
    QFile routeInfoFile(routeInfoExport);
    QVERIFY(routeInfoFile.open(QIODevice::ReadOnly));
    QVERIFY(routeInfoFile.readAll().contains("route_info_surface"));
    QVERIFY(routeInfoTracks.setBatchAppearance({"route-info.gpx"}, {{"coloring", "speed"}}));
    QVERIFY(!routeInfoTracks.appearance(routeInfoRow).contains("unsupportedColoring"));
    const auto importedSegment = imported.visibleSegments().first();
    QVERIFY(importedSegment.showArrows);
    QVERIFY(!importedSegment.start && !importedSegment.finish);
    QCOMPARE(importedSegment.visualization, QStringLiteral("fixed_height"));
    QCOMPARE(importedSegment.fixedHeight, 234.0);
    QVERIFY(imported.setBatchAppearance({"styled.gpx"}, {{"visualization", ""}, {"showStartFinish", true},
        {"showArrows", false}, {"coloring", ""}, {"lineStyle", "dotted"}, {"wallColor", "solid"}}));
    const auto importedReopened = Tracks(importedRoot).visibleSegments().first();
    QVERIFY(importedReopened.visualization.isEmpty());
    QVERIFY(importedReopened.start && importedReopened.finish);
    const auto exportedPath = directory.filePath("exported.gpx");
    QVERIFY(imported.exportGpx("styled.gpx", QUrl::fromLocalFile(exportedPath)));
    QFile original(importedRoot + "/styled.gpx");
    QVERIFY(original.open(QIODevice::ReadOnly));
    QCOMPARE(original.readAll(), styledGpx);
    QFile exported(exportedPath);
    QVERIFY(exported.open(QIODevice::ReadOnly));
    const auto exportBytes = exported.readAll();
    QVERIFY(exportBytes.contains("custom:show_arrows>keep"));
    QVERIFY(exportBytes.contains("custom:other custom:attr=\"yes\">untouched"));
    QXmlStreamReader xml(exportBytes);
    QMap<QString, QString> exportedValues;
    while (!xml.atEnd()) {
        xml.readNext();
        if (xml.isStartElement() && xml.namespaceUri() == u"https://osmand.net/docs/technical/osmand-file-formats/osmand-gpx")
            exportedValues.insert(xml.name().toString(), xml.readElementText());
    }
    QVERIFY(!xml.hasError());
    QCOMPARE(exportedValues.value("coloring_type"), QStringLiteral("solid"));
    QCOMPARE(exportedValues.value("line_3d_visualization_by_type"), QStringLiteral("none"));
    Tracks exportedTracks(directory.path());
    const auto exportedRow = exportedTracks.rowForFile("exported.gpx");
    QVERIFY(exportedRow >= 0);
    const auto exportedAppearance = exportedTracks.appearance(exportedRow);
    QVERIFY(!exportedAppearance.value("showArrows").toBool());
    QVERIFY(exportedAppearance.value("showStartFinish").toBool());
    QCOMPARE(exportedAppearance.value("lineStyle").toString(), QStringLiteral("dotted"));
    QCOMPARE(exportedAppearance.value("wallColor").toString(), QStringLiteral("solid"));
    QVERIFY(exportedAppearance.value("visualization").toString().isEmpty());
    QVERIFY(exportedAppearance.value("coloring").toString().isEmpty());
    QVERIFY(imported.setBatchAppearance({"styled.gpx"}, {{"visualization", "heart_rate"},
        {"showStartFinish", false}, {"coloring", "speed"}, {"exaggeration", 2.5}}));
    const auto secondPath = directory.filePath("exported-heart.gpx");
    QVERIFY(imported.exportGpx("styled.gpx", QUrl::fromLocalFile(secondPath)));
    Tracks secondImport(directory.path());
    const auto secondAppearance = secondImport.appearance(secondImport.rowForFile("exported-heart.gpx"));
    QCOMPARE(secondAppearance.value("visualization").toString(), QStringLiteral("heart_rate"));
    QCOMPARE(secondAppearance.value("coloring").toString(), QStringLiteral("speed"));
    QCOMPARE(secondAppearance.value("exaggeration").toDouble(), 2.5);
    QVERIFY(!secondAppearance.value("showStartFinish").toBool());
    QVERIFY(!imported.exportGpx("styled.gpx", QUrl::fromLocalFile(importedRoot + "/styled.gpx")));
    QVERIFY(!imported.exportGpx("styled.gpx", QUrl::fromLocalFile(directory.filePath("missing/output.gpx"))));
    const auto protectedPath = directory.filePath("protected.gpx");
    QVERIFY(MapDownloadFixtures::writeFile(protectedPath, "existing output"));
    QVERIFY(MapDownloadFixtures::writeFile(importedRoot + "/styled.gpx", "<gpx><extensions>"));
    QVERIFY(!imported.exportGpx("styled.gpx", QUrl::fromLocalFile(protectedPath)));
    QFile protectedOutput(protectedPath);
    QVERIFY(protectedOutput.open(QIODevice::ReadOnly));
    QCOMPARE(protectedOutput.readAll(), QByteArray("existing output"));
    QFile file(directory.filePath("speed.gpx"));
    QVERIFY(file.open(QIODevice::ReadOnly));
    QCOMPARE(file.readAll(), gpx);
}

void MapViewTest::colorsTracksBySpeedWithTouch()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QByteArray gpx = "<gpx version=\"1.1\"><trk><trkseg>"
        "<trkpt lat=\"56\" lon=\"24\"><time>2020-01-01T00:00:00Z</time></trkpt>"
        "<trkpt lat=\"56\" lon=\"24.001\"><time>2020-01-01T00:00:10Z</time></trkpt>"
        "<trkpt lat=\"56\" lon=\"24.003\"><time>2020-01-01T00:00:20Z</time></trkpt>"
        "</trkseg></trk></gpx>";
    QVERIFY(MapDownloadFixtures::writeFile(directory.filePath("speed.gpx"), gpx));
    Tracks tracks(directory.path());
    const int row = tracks.rowForFile("speed.gpx");
    QVERIFY(row >= 0);
    tracks.setShown(row, true);

    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 800},
                                 {QStringLiteral("tracks"), QVariant::fromValue(&tracks)}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window && QTest::qWaitForWindowActive(window));
    auto *action = window->findChild<QObject *>(QStringLiteral("tracksAction"));
    QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
    auto *touch = QTest::createTouchDevice();
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    const auto tap = [&](const QPoint &position) {
        QVERIFY(QRect(QPoint(), window->size()).contains(position));
        QTest::touchEvent(window, touch).press(0, position, window);
        QTest::touchEvent(window, touch).release(0, position, window);
    };
    QTRY_VERIFY(item("trackEntry") && item("trackEntry")->isVisible());
    waitForLayers(window);
    QVERIFY(!window->grabWindow().isNull());
    tap(item("trackEntry")->mapToScene(QPointF(40, item("trackEntry")->height() / 2)).toPoint());
    QTRY_VERIFY(item("trackAppearance") && item("trackAppearance")->isVisible());
    waitForLayers(window);
    QVERIFY(!window->grabWindow().isNull());
    tap(sceneCenter(item("trackAppearance")));
    QTRY_VERIFY(item("trackColoring") && item("trackColoring")->isVisible());
    QVERIFY(!window->grabWindow().isNull());
    tap(sceneCenter(item("trackColoring")));
    QTRY_VERIFY(item("trackColoring-speed") && item("trackColoring-speed")->isVisible());
    QVERIFY(!window->grabWindow().isNull());
    tap(sceneCenter(item("trackColoring-speed")));
    QTRY_COMPARE(item("trackColoring")->property("currentValue").toString(), QStringLiteral("speed"));
    saveScreenshot(window, QStringLiteral("phone-track-color-by-speed.png"));
    QTRY_VERIFY(item("saveTrackAppearance") && item("saveTrackAppearance")->isVisible());
    tap(sceneCenter(item("saveTrackAppearance")));
    QTRY_COMPARE(tracks.appearance(row).value("coloring").toString(), QStringLiteral("speed"));
    const auto segments = tracks.visibleSegments();
    QCOMPARE(segments.size(), 1);
    QCOMPARE(segments.first().colors.size(), segments.first().points.size());
}

void MapViewTest::sortsSavedTracks()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto writeTrack = [&](const QString &name, double longitude, double length,
                                const QString &created, const QString &end, int modifiedDay) {
        QFile file(directory.filePath(name + QStringLiteral(".gpx")));
        QVERIFY(file.open(QIODevice::ReadWrite));
        const auto gpx = QStringLiteral(
            "<gpx version=\"1.1\"><metadata><time>%1</time></metadata><trk><trkseg>"
            "<trkpt lat=\"56\" lon=\"%2\"><time>2020-01-01T00:00:00Z</time></trkpt>"
            "<trkpt lat=\"56\" lon=\"%3\"><time>2020-01-01T%4Z</time></trkpt>"
            "</trkseg></trk></gpx>")
            .arg(created).arg(longitude).arg(longitude + length).arg(end).toUtf8();
        QCOMPARE(file.write(gpx), gpx.size());
        QVERIFY(file.flush());
        QVERIFY(file.setFileTime(QDateTime(QDate(2025, 1, modifiedDay), QTime(0, 0), QTimeZone::UTC),
                                 QFileDevice::FileModificationTime));
    };
    writeTrack("Zulu", 24, .02, "2024-01-01T00:00:00Z", "00:00:30", 3);
    writeTrack("Alpha", 25, .01, "2024-01-02T00:00:00Z", "00:01:00", 2);
    writeTrack("Beta", 26, .03, {}, "00:00:10", 1);
    writeTrack("Gamma", 26.75, .015, "2024-01-02T00:00:00Z", "00:00:20", 2);
    Tracks tracks(directory.path());
    TrackList view;
    view.setTracks(&tracks);
    QAbstractItemModelTester tester(&view, QAbstractItemModelTester::FailureReportingMode::QtTest);
    const auto names = [&] {
        QStringList result;
        const auto role = view.roleNames().key("name");
        for (int i = 0; i < view.rowCount(); ++i)
            result.append(view.data(view.index(i, 0), role).toString());
        return result;
    };
    QCOMPARE(tracks.sortMode(), Tracks::LastModified);
    QCOMPARE(names(), (QStringList{"Zulu", "Alpha", "Gamma", "Beta"}));
    const auto check = [&](Tracks::SortMode mode, const QStringList &expected) {
        QVERIFY(tracks.setSortMode(mode));
        QCOMPARE(names(), expected);
    };
    check(Tracks::NameAscending, {"Alpha", "Beta", "Gamma", "Zulu"});
    check(Tracks::NameDescending, {"Zulu", "Gamma", "Beta", "Alpha"});
    check(Tracks::DateAscending, {"Alpha", "Gamma", "Zulu", "Beta"});
    check(Tracks::DateDescending, {"Beta", "Zulu", "Alpha", "Gamma"});
    check(Tracks::DistanceAscending, {"Alpha", "Gamma", "Zulu", "Beta"});
    check(Tracks::DistanceDescending, {"Beta", "Zulu", "Gamma", "Alpha"});
    check(Tracks::DurationAscending, {"Beta", "Gamma", "Zulu", "Alpha"});
    check(Tracks::DurationDescending, {"Alpha", "Zulu", "Gamma", "Beta"});
    view.setReference({56, 24});
    check(Tracks::Nearest, {"Zulu", "Alpha", "Beta", "Gamma"});
    view.setReference({56, 26});
    QCOMPARE(names(), (QStringList{"Beta", "Gamma", "Alpha", "Zulu"}));
    view.setReference({});
    check(Tracks::NearestToMapCenter, {"Alpha", "Beta", "Gamma", "Zulu"});

    check(Tracks::NameAscending, {"Alpha", "Beta", "Gamma", "Zulu"});
    const int row = tracks.rowForFile(QStringLiteral("Zulu.gpx"));
    QCOMPARE(tracks.renameTrack(row, QStringLiteral("Aardvark")), QStringLiteral("Aardvark"));
    QCOMPARE(names(), (QStringList{"Aardvark", "Alpha", "Beta", "Gamma"}));
    QCOMPARE(tracks.rowForFile(QStringLiteral("Aardvark.gpx")), row);
    QVERIFY(tracks.removeTrack(row));
    QCOMPARE(names(), (QStringList{"Alpha", "Beta", "Gamma"}));
    Tracks reopened(directory.path());
    QCOMPARE(reopened.sortMode(), Tracks::NameAscending);

    QVERIFY(QFile::remove(directory.filePath(QStringLiteral("selection.ini"))));
    QVERIFY(QDir().mkdir(directory.filePath(QStringLiteral("selection.ini"))));
    QVERIFY(!tracks.setSortMode(Tracks::NameDescending));
    QVERIFY(!tracks.error().isEmpty());
    QCOMPARE(tracks.sortMode(), Tracks::NameAscending);
    QCOMPARE(names(), (QStringList{"Alpha", "Beta", "Gamma"}));
}

void MapViewTest::sortsSavedTracksWithTouch()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto path = directory.filePath(QStringLiteral("tracks"));
    QVERIFY(QDir().mkdir(path));
    const auto writeTrack = [&](const QString &name, double longitude) {
        QFile file(QDir(path).filePath(name + QStringLiteral(".gpx")));
        QVERIFY(file.open(QIODevice::WriteOnly));
        const auto gpx = QStringLiteral("<gpx version=\"1.1\"><trk><trkseg>"
                                        "<trkpt lat=\"56.926\" lon=\"%1\"/>"
                                        "<trkpt lat=\"56.927\" lon=\"%1\"/>"
                                        "</trkseg></trk></gpx>").arg(longitude).toUtf8();
        QCOMPARE(file.write(gpx), gpx.size());
    };
    const QPointF riga(24.1595, 56.926);
    writeTrack("Near map", riga.x());
    writeTrack("Near fix", 25);
    Tracks tracks(path);
    Favorites favorites(directory.filePath(QStringLiteral("favorites.gpx")));
    auto *source = new TestPositionSource;
    MapLocation location(source);
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("width"), 1200}, {QStringLiteral("height"), 900},
                                 {QStringLiteral("tracks"), QVariant::fromValue(&tracks)},
                                 {QStringLiteral("favorites"), QVariant::fromValue(&favorites)},
                                 {QStringLiteral("location"), QVariant::fromValue(&location)}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window && QTest::qWaitForWindowExposed(window));
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    map->restoreMaps({QUrl::fromLocalFile(QStringLiteral(OSMLIN_TEST_MAP))}, riga, 16);
    QTRY_COMPARE(map->zoom(), 16);

    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    auto *touch = QTest::createTouchDevice();
    const auto tap = [window, touch](QQuickItem *control) {
        QVERIFY(control && control->isVisible());
        const auto position = sceneCenter(control);
        QTest::touchEvent(window, touch).press(0, position, window);
        QTest::touchEvent(window, touch).release(0, position, window);
    };
    const auto first = [&]() -> QQuickItem * {
        QQuickItem *entry = nullptr;
        if (auto *list = item("trackFiles"))
            QMetaObject::invokeMethod(list, "itemAtIndex", Q_RETURN_ARG(QQuickItem *, entry), Q_ARG(int, 0));
        return entry;
    };
    const auto firstName = [&] {
        return first() ? first()->property("name").toString() : QString();
    };
    const auto sort = [&](const char *option) {
        auto *action = window->findChild<QObject *>(QStringLiteral("sortTracksAction"));
        QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
        auto *dialog = window->findChild<QObject *>(QStringLiteral("trackSortDialog"));
        QVERIFY(dialog);
        QTRY_VERIFY(dialog->property("opened").toBool());
        if (dialog->property("compact").toBool()) {
            auto *overlay = dialog->property("parent").value<QQuickItem *>();
            QVERIFY(overlay);
            QCOMPARE(dialog->property("width").toReal(), overlay->width());
            QVERIFY(qAbs(dialog->property("y").toReal() + dialog->property("height").toReal()
                         - overlay->height()) < 1);
        }
        saveScreenshot(window, QStringLiteral("phone-track-sort.png"));
        tap(item(option));
        QTRY_VERIFY(!dialog->property("visible").toBool());
    };

    auto *action = window->findChild<QObject *>(QStringLiteral("tracksAction"));
    QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
    QTRY_VERIFY(item("tracksPage") && item("tracksPage")->isVisible());
    waitForLayers(window);
    auto *sortActionObject = window->findChild<QObject *>(QStringLiteral("sortTracksAction"));
    QVERIFY(sortActionObject);
    QQuickItem *sortButton = nullptr;
    for (auto *control : window->findChildren<QQuickItem *>()) {
        if (control->isVisible() && control->property("action").value<QObject *>() == sortActionObject) {
            sortButton = control;
            break;
        }
    }
    QVERIFY(sortButton);
    QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, sceneCenter(sortButton));
    auto *keyboardDialog = window->findChild<QObject *>(QStringLiteral("trackSortDialog"));
    QVERIFY(keyboardDialog);
    QTRY_VERIFY(keyboardDialog->property("opened").toBool());
    auto *keyboardOption = item("trackSortOption1");
    QVERIFY(keyboardOption);
    for (int i = 0; i < 24 && window->activeFocusItem() != keyboardOption; ++i)
        QTest::keyClick(window, Qt::Key_Tab);
    QVERIFY2(window->activeFocusItem() == keyboardOption, "Sort option is not keyboard reachable");
    QTest::keyClick(window, Qt::Key_Space);
    QTRY_VERIFY(!keyboardDialog->property("visible").toBool());
    QCOMPARE(tracks.sortMode(), Tracks::NearestToMapCenter);
    QTRY_COMPARE(window->activeFocusItem(), sortButton);
    QTest::keyClick(window, Qt::Key_Space);
    QTRY_VERIFY(keyboardDialog->property("opened").toBool());
    QTest::keyClick(window, Qt::Key_Escape);
    QTRY_VERIFY(!keyboardDialog->property("visible").toBool());
    QTRY_COMPARE(window->activeFocusItem(), sortButton);
    QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, sceneCenter(sortButton));
    QTRY_VERIFY(keyboardDialog->property("opened").toBool());
    QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, QPoint(10, 10));
    QTRY_VERIFY(!keyboardDialog->property("visible").toBool());
    QTRY_COMPARE(window->activeFocusItem(), sortButton);
    auto *sortAction = window->findChild<QObject *>(QStringLiteral("sortTracksAction"));
    QVERIFY(sortAction && QMetaObject::invokeMethod(sortAction, "trigger"));
    auto *sortDialog = window->findChild<QObject *>(QStringLiteral("trackSortDialog"));
    QVERIFY(sortDialog);
    QTRY_VERIFY(sortDialog->property("opened").toBool());
    const auto originalSort = tracks.sortMode();
    auto *selectedOption = item(qPrintable(QStringLiteral("trackSortOption%1").arg(originalSort)));
    QVERIFY(selectedOption && selectedOption->property("checked").toBool());
    if (sortDialog->property("compact").toBool()) {
        auto *selectedIcon = item(qPrintable(QStringLiteral("trackSortIcon%1").arg(originalSort)));
        QVERIFY(selectedIcon && selectedIcon->isVisible());
        QCOMPARE(selectedIcon->property("color"), sortDialog->property("accent"));
    } else {
        auto *selectedCheck = item(qPrintable(QStringLiteral("trackSortCheck%1").arg(originalSort)));
        QVERIFY(selectedCheck && selectedCheck->isVisible());
    }
    auto *lastModifiedDivider = item("trackSortDivider2");
    QVERIFY(lastModifiedDivider);
    QVERIFY(lastModifiedDivider->isVisible());
    tap(item("cancelTrackSort"));
    QTRY_VERIFY(!sortDialog->property("visible").toBool());
    QCOMPARE(tracks.sortMode(), originalSort);
    sort("trackSortOption1");
    QCOMPARE(tracks.sortMode(), Tracks::NearestToMapCenter);
    QTRY_COMPARE(firstName(), QStringLiteral("Near map"));
    sort("trackSortOption0");
    QCOMPARE(tracks.sortMode(), Tracks::Nearest);
    QTRY_COMPARE(source->starts, 1);
    QTRY_COMPARE(firstName(), QStringLiteral("Near map"));
    source->report({25, riga.y()}, 1);
    QTRY_COMPARE(firstName(), QStringLiteral("Near fix"));
    QVERIFY(!location.following());

    QVERIFY(QMetaObject::invokeMethod(item("tracksPage"), "closeRequested"));
    waitForLayers(window);
    QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject *>(QStringLiteral("myPlacesAction")), "trigger"));
    QTRY_VERIFY(item("myPlacesTracksTab") && item("myPlacesTracksTab")->isVisible());
    waitForLayers(window);
    tap(item("myPlacesTracksTab"));
    QTRY_COMPARE(firstName(), QStringLiteral("Near fix"));
    sort("trackSortOption1");
    QTRY_COMPARE(firstName(), QStringLiteral("Near map"));
    tap(sceneItem(first(), QStringLiteral("trackShown")));
    QTRY_VERIFY(!tracks.isShown(tracks.rowForFile(QStringLiteral("Near map.gpx"))));
    QVERIFY(tracks.isShown(tracks.rowForFile(QStringLiteral("Near fix.gpx"))));
    const auto point = first()->mapToScene({40, first()->height() / 2}).toPoint();
    QTest::touchEvent(window, touch).press(0, point, window);
    QTest::touchEvent(window, touch).release(0, point, window);
    QTRY_VERIFY(item("trackOverviewPage") && item("trackOverviewPage")->isVisible());
    QCOMPARE(item("trackOverviewPage")->property("title").toString(), QStringLiteral("Near map"));
}

void MapViewTest::managesPhysicalTrackFolders()
{
    using namespace MapDownloadFixtures;
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QDir root(directory.filePath(QStringLiteral("tracks")));
    const auto source = directory.filePath(QStringLiteral("River.gpx"));
    QVERIFY(writeFile(source, waypointGroupGpx));
    Tracks tracks(root.path());
    QVERIFY(tracks.createFolder({}, QStringLiteral("Trips")));
    QVERIFY(tracks.createFolder(QStringLiteral("Trips"), QStringLiteral("Spring")));
    QVERIFY(tracks.createFolder({}, QStringLiteral("Archive")));
    QVERIFY(!tracks.createFolder({}, QStringLiteral("Trips")));
    QVERIFY(!tracks.createFolder({}, QStringLiteral("../escape")));
    QVERIFY(!tracks.createFolder(QStringLiteral("Trips/"), QStringLiteral("Invalid parent")));
    QVERIFY(!tracks.importGpx(QUrl::fromLocalFile(source), QStringLiteral("../escape")));
    QVERIFY(QFile::link(directory.path(), root.filePath(QStringLiteral("Alias"))));
    QVERIFY(!tracks.importGpx(QUrl::fromLocalFile(source), QStringLiteral("Alias")));
    QVERIFY(!tracks.removeFolder(QStringLiteral("Alias")));
    QVERIFY(tracks.importGpx(QUrl::fromLocalFile(source)));
    QVERIFY(tracks.importGpx(QUrl::fromLocalFile(source), QStringLiteral("Trips/Spring")));
    QCOMPARE(tracks.countInFolder(QStringLiteral("Trips")), 1);
    TrackList list;
    list.setTracks(&tracks);
    QAbstractItemModelTester tester(&list, QAbstractItemModelTester::FailureReportingMode::QtTest);
    QCOMPARE(list.rowCount(), 1);
    list.setFolder(QStringLiteral("Trips"));
    QCOMPARE(list.rowCount(), 0);
    list.setFolder(QStringLiteral("Trips/Spring"));
    QCOMPARE(list.rowCount(), 1);
    QCOMPARE(list.sortMode(), Tracks::NameAscending);
    QVERIFY(tracks.setSubfolderSortMode(QStringLiteral("Trips"), Tracks::DurationAscending));
    QCOMPARE(list.sortMode(), Tracks::DurationAscending);
    QCOMPARE(tracks.folderSortMode("Trips"), Tracks::NameAscending);
    QCOMPARE(tracks.folderSortMode("Archive"), Tracks::NameAscending);
    QCOMPARE(tracks.folderSortMode("rec"), Tracks::LastModified);
    QCOMPARE(tracks.folderSortMode("import"), Tracks::LastModified);
    QVERIFY(!tracks.setSubfolderSortMode("Trips", Tracks::ValueDescending));
    QVERIFY(tracks.setFolderSortMode(QStringLiteral("Trips/Spring"), Tracks::DurationAscending));
    QCOMPARE(list.sortMode(), Tracks::DurationAscending);
    QCOMPARE(tracks.sortMode(), Tracks::LastModified);

    MapMarkers markers(directory.filePath(QStringLiteral("markers.json")), nullptr, &tracks);
    const QString original = QStringLiteral("Trips/Spring/River.gpx");
    const int row = tracks.rowForFile(original);
    QVERIFY(row >= 0);
    QVERIFY(tracks.setAppearance(row, QStringLiteral("#ff123456"), QStringLiteral("12")));
    QVERIFY(tracks.setSplitOptions(row, QStringLiteral("distance"), 200));
    QVERIFY(markers.setWaypointCategories(original, {QStringLiteral("Walks")}));
    QCOMPARE(markers.rowCount(), 1);
    const auto activeColor = markers.activeMarkers().constFirst().color;
    QVERIFY(!tracks.moveFolder(QStringLiteral("Trips"), QStringLiteral("Trips/Spring")));
    QVERIFY(!tracks.moveTrack(original, {}));
    QVERIFY(!tracks.renameFolder(QStringLiteral("Trips"), QStringLiteral("Archive")));
    QVERIFY(root.exists(QStringLiteral("Trips/Spring/River.gpx")));
    QVERIFY(root.exists(QStringLiteral("Archive")));
    QCOMPARE(tracks.fileName(row), original);
    QCOMPARE(markers.selectedWaypointCategories(original), QStringList{QStringLiteral("Walks")});
    QVERIFY(tracks.renameFolder(QStringLiteral("Trips"), QStringLiteral("Journeys")));
    QCOMPARE(list.rowCount(), 0);
    QCOMPARE(tracks.fileName(row), QStringLiteral("Journeys/Spring/River.gpx"));
    QVERIFY(tracks.moveFolder(QStringLiteral("Journeys"), QStringLiteral("Archive")));
    const auto folder = QStringLiteral("Archive/Journeys/Spring");
    const auto moved = folder + QStringLiteral("/River.gpx");
    QCOMPARE(tracks.fileName(row), moved);
    QCOMPARE(markers.selectedWaypointCategories(moved), QStringList{QStringLiteral("Walks")});
    QCOMPARE(markers.activeMarkers().constFirst().color, activeColor);
    QVERIFY(tracks.document(row));
    tracks.setShown(row, false);
    QCOMPARE(markers.rowCount(), 0);
    QCOMPARE(tracks.renameTrack(row, QStringLiteral("Bridge")), QStringLiteral("Bridge"));
    const auto renamed = folder + QStringLiteral("/Bridge.gpx");
    QCOMPARE(tracks.fileName(row), renamed);
    QVERIFY(tracks.moveTrack(renamed, QStringLiteral("Archive")));
    QCOMPARE(tracks.fileName(row), QStringLiteral("Archive/Bridge.gpx"));
    {
        Tracks reopened(root.path());
        QCOMPARE(reopened.folders(), (QStringList{"Archive", "Archive/Journeys", folder}));
        QCOMPARE(reopened.rowCount(), 2);
        QCOMPARE(reopened.folderSortMode(folder), Tracks::DurationAscending);
        const int reopenedRow = reopened.rowForFile(QStringLiteral("Archive/Bridge.gpx"));
        QVERIFY(reopenedRow >= 0);
        QVERIFY(!reopened.isShown(reopenedRow));
        QCOMPARE(reopened.appearance(reopenedRow), tracks.appearance(row));
        QCOMPARE(reopened.splitOptions(reopenedRow), tracks.splitOptions(row));
        MapMarkers restored(directory.filePath(QStringLiteral("markers.json")), nullptr, &reopened);
        QCOMPARE(restored.selectedWaypointCategories(reopened.fileName(reopenedRow)),
                 QStringList{QStringLiteral("Walks")});
    }

    const auto settings = root.filePath(QStringLiteral("selection.ini"));
    QVERIFY(QFile::rename(settings, settings + QStringLiteral(".saved")));
    QVERIFY(QDir().mkdir(settings));
    QVERIFY(!tracks.renameFolder(QStringLiteral("Archive"), QStringLiteral("Blocked")));
    QVERIFY(root.exists(QStringLiteral("Archive/Bridge.gpx")));
    QVERIFY(!root.exists(QStringLiteral("Blocked")));
    QCOMPARE(tracks.fileName(row), QStringLiteral("Archive/Bridge.gpx"));
    QVERIFY(tracks.folders().contains(folder));
    QCOMPARE(tracks.folderSortMode(folder), Tracks::DurationAscending);
    QVERIFY(!tracks.moveTrack(tracks.fileName(row), {}));
    QVERIFY(root.exists(QStringLiteral("Archive/Bridge.gpx")));
    QVERIFY(QDir().rmdir(settings));
    QVERIFY(QFile::rename(settings + QStringLiteral(".saved"), settings));
    QVERIFY(tracks.setShown(row, true));
    QCOMPARE(tracks.countInFolder(QStringLiteral("Archive")), 1);
    QSignalSpy visibility(&tracks, &Tracks::visibilityChanged);
    QSignalSpy removed(&tracks, &Tracks::trackRemoved);
    QVERIFY(tracks.removeFolder(QStringLiteral("Archive")));
    QCOMPARE(visibility.size(), 1);
    QCOMPARE(removed.size(), 1);
    QCOMPARE(removed.first().first().toString(), QStringLiteral("Archive/Bridge.gpx"));
    QVERIFY(!tracks.shownFiles().contains(QStringLiteral("Archive/Bridge.gpx")));
    QVERIFY(tracks.folders().isEmpty());
    QCOMPARE(tracks.rowCount(), 1);
    QVERIFY(!root.exists(QStringLiteral("Archive")));
    QVERIFY(root.exists(QStringLiteral("River.gpx")));
    QVERIFY(markers.selectedWaypointCategories(QStringLiteral("Archive/Bridge.gpx")).isEmpty());
    QVERIFY(!tracks.removeFolder({}));
    Tracks reopened(root.path());
    QCOMPARE(reopened.rowCount(), 1);
    QVERIFY(!reopened.shownFiles().contains(QStringLiteral("Archive/Bridge.gpx")));

    QVERIFY(tracks.createFolder({}, QStringLiteral("Blocked")));
    QVERIFY(tracks.importGpx(QUrl::fromLocalFile(source), QStringLiteral("Blocked")));
    QVERIFY(QFile::rename(settings, settings + QStringLiteral(".saved")));
    QVERIFY(QDir().mkdir(settings));
    QVERIFY(!tracks.removeFolder(QStringLiteral("Blocked")));
    QVERIFY(!tracks.error().isEmpty());
    QVERIFY(!root.exists(QStringLiteral("Blocked")));
    QCOMPARE(tracks.rowForFile(QStringLiteral("Blocked/River.gpx")), -1);
    QVERIFY(QDir().rmdir(settings));
    QVERIFY(QFile::rename(settings + QStringLiteral(".saved"), settings));
}

void MapViewTest::summarizesTrackFolders()
{
    using MapDownloadFixtures::writeFile;
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto recorded = directory.filePath("Recorded.gpx");
    const auto waypoint = directory.filePath("Waypoint.gpx");
    QVERIFY(writeFile(recorded, R"(<gpx><trk><trkseg>
        <trkpt lat="56" lon="24"><ele>100</ele><time>2024-06-02T12:00:00Z</time></trkpt>
        <trkpt lat="56" lon="24.003"><ele>115</ele></trkpt>
        <trkpt lat="56" lon="24.006"><ele>130</ele></trkpt>
        <trkpt lat="56" lon="24.01"><ele>150</ele><time>2024-06-02T13:02:03.6Z</time></trkpt>
        </trkseg></trk></gpx>)"));
    QVERIFY(writeFile(waypoint, R"(<gpx><wpt lat="56" lon="24"/></gpx>)"));

    Tracks tracks(directory.filePath("tracks"));
    QVERIFY(tracks.createFolder({}, "Trips"));
    QVERIFY(tracks.createFolder("Trips", "Spring"));
    QVERIFY(tracks.createFolder({}, "Archive"));
    QVERIFY(tracks.importGpx(QUrl::fromLocalFile(recorded), "Trips/Spring"));
    QVERIFY(tracks.importGpx(QUrl::fromLocalFile(waypoint)));
    QVERIFY(tracks.setShownFiles({}));
    TrackList list;
    list.setTracks(&tracks);
    QCOMPARE(list.statistics().value("count").toInt(), 2);
    QCOMPARE(list.statistics().value("fileSize").toLongLong(), QFileInfo(recorded).size() + QFileInfo(waypoint).size());

    list.setFolder("Trips");
    QCOMPARE(list.rowCount(), 0);
    const auto summary = list.statistics();
    QCOMPARE(summary.value("count").toInt(), 1);
    const auto distance = summary.value("distance").toDouble();
    QVERIFY(distance > 600 && distance < 650);
    QCOMPARE(summary.value("uphill").toDouble(), 50.0);
    QCOMPARE(summary.value("downhill").toDouble(), 0.0);
    QCOMPARE(summary.value("duration").toLongLong(), 3724);
    QCOMPARE(summary.value("fileSize").toLongLong(), QFileInfo(recorded).size());
    QCOMPARE(UnitFormatter::digitalDuration(3724), QStringLiteral("1:02:04"));
    QCOMPARE(UnitFormatter::digitalDuration(4), QStringLiteral("0:04"));

    QSignalSpy changed(&list, &TrackList::statisticsChanged);
    QVERIFY(tracks.moveTrack("Trips/Spring/Recorded.gpx", "Archive"));
    QVERIFY(!changed.isEmpty());
    QVERIFY(list.statistics().isEmpty());
    list.setFolder("Archive");
    QCOMPARE(list.statistics(), summary);

    list.setSearching(true);
    QVERIFY(list.statistics().isEmpty());
    list.setSmartFolder("Outdoors");
    list.setCriteria({{"name", "Recorded"}});
    list.setOrganization({{"type", "ACTIVITY"}});
    QCOMPARE(list.statistics(), summary);
    list.setGroup("-");
    QCOMPARE(list.statistics(), summary);
    list.setCriteria({{"visible", true}});
    QVERIFY(list.statistics().isEmpty());
    QVERIFY(tracks.setShown(tracks.rowForFile("Archive/Recorded.gpx"), true));
    QCOMPARE(list.statistics(), summary);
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
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                 {QStringLiteral("tracks"), QVariant::fromValue(&tracks)},
                                 {QStringLiteral("placeBackup"), QVariant::fromValue(&backup)}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window && QTest::qWaitForWindowExposed(window));
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    const auto trigger = [window](const char *name) {
        auto *action = window->findChild<QObject *>(QString::fromLatin1(name));
        QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
    };
    auto *touch = QTest::createTouchDevice();
    const auto tap = [window, touch, &item](const char *name) {
        auto *control = item(name);
        QVERIFY(control && control->isVisible());
        const auto position = sceneCenter(control);
        QTest::touchEvent(window, touch).press(0, position, window);
        QTest::touchEvent(window, touch).release(0, position, window);
    };
    trigger("tracksAction");
    QTRY_VERIFY(item("trackFolder-Trips") && item("trackFolder-Trips")->isVisible());
    waitForLayers(window);
    tap("trackFolder-Trips");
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
        if (!QTest::qWaitFor([&] {
            const auto *button = item("manageTrackFolders");
            const auto *list = item("trackFiles");
            return button && list && button->isVisible() && button->isEnabled()
                && list->contains(list->mapFromScene(sceneCenter(button)));
        }) || window->grabWindow().isNull())
            return false;
        tap("manageTrackFolders");
        if (!QTest::qWaitFor([&] {
            const auto *action = item(name);
            return popupVisible("trackFolderMenu") && action && action->isVisible() && action->isEnabled();
        }))
            return false;
        tap(name);
        return true;
    };
    QVERIFY2(chooseFolderAction("newTrackFolderAction"), "newTrackFolderAction");
    QTRY_VERIFY(item("trackFolderName") && item("trackFolderName")->isVisible());
    tap("trackFolderName");
    item("trackFolderName")->setProperty("text", QStringLiteral("../invalid"));
    tap("saveTrackFolder");
    auto *folderError = item("trackFolderError");
    QTRY_VERIFY(folderError && folderError->isVisible());
    auto *accessibleFolderError = QAccessible::queryAccessibleInterface(folderError);
    QVERIFY(accessibleFolderError);
    QCOMPARE(accessibleFolderError->role(), QAccessible::AlertMessage);
    QVERIFY(!accessibleFolderError->text(QAccessible::Name).isEmpty());
    item("trackFolderName")->setProperty("text", QStringLiteral("Spring"));
    auto *nameDialog = window->findChild<QObject *>(QStringLiteral("trackFolderNameDialog"));
    QVERIFY(nameDialog);
    QSignalSpy nameDialogClosed(nameDialog, SIGNAL(closed()));
    QVERIFY(nameDialogClosed.isValid());
    tap("saveTrackFolder");
    QTRY_COMPARE(nameDialogClosed.size(), 1);
    QTRY_VERIFY(item("trackFolder-Trips/Spring") && item("trackFolder-Trips/Spring")->isVisible());
    saveScreenshot(window, QStringLiteral("phone-track-folders.png"));
    QVERIFY2(chooseFolderAction("renameTrackFolderAction"), "renameTrackFolderAction");
    QTRY_VERIFY(item("trackFolderName") && item("trackFolderName")->isVisible());
    item("trackFolderName")->setProperty("text", QStringLiteral("Journeys"));
    tap("saveTrackFolder");
    QTRY_COMPARE(nameDialogClosed.size(), 2);
    QTRY_COMPARE(item("tracksPage")->property("folder").toString(), QStringLiteral("Journeys"));
    QTRY_VERIFY(item("trackFolder-Journeys/Spring") && item("trackFolder-Journeys/Spring")->isVisible());
    tap("moveTrackToFolder");
    QTRY_VERIFY(item("trackFolderDestination") && item("trackFolderDestination")->isVisible());
    const auto sourceTrack = directory.filePath(QStringLiteral("tracks/Journeys/River.gpx"));
    const auto parkedTrack = sourceTrack + QStringLiteral(".parked");
    QVERIFY(QFile::rename(sourceTrack, parkedTrack));
    tap("confirmTrackFolderMove");
    auto *moveError = item("trackFolderMoveError");
    QTRY_VERIFY(moveError && moveError->isVisible());
    auto *accessibleMoveError = QAccessible::queryAccessibleInterface(moveError);
    QVERIFY(accessibleMoveError);
    QCOMPARE(accessibleMoveError->role(), QAccessible::AlertMessage);
    QCOMPARE(accessibleMoveError->text(QAccessible::Name), tracks.error());
    QCOMPARE(tracks.fileName(0), QStringLiteral("Journeys/River.gpx"));
    QVERIFY(QFile::rename(parkedTrack, sourceTrack));
    tap("confirmTrackFolderMove");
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
    tap("confirmTrackFolderDelete");
    auto *deleteError = item("deleteTrackFolderError");
    QTRY_VERIFY(deleteError && deleteError->isVisible());
    auto *accessibleDeleteError = QAccessible::queryAccessibleInterface(deleteError);
    QVERIFY(accessibleDeleteError);
    QCOMPARE(accessibleDeleteError->role(), QAccessible::AlertMessage);
    QCOMPARE(accessibleDeleteError->text(QAccessible::Name), tracks.error());
    QVERIFY(tracks.folders().contains(QStringLiteral("Journeys")));
    QVERIFY(QDir().rename(parkedPath, folderPath));
    tap("confirmTrackFolderDelete");
    QTRY_VERIFY(tracks.folders().isEmpty());
    QTRY_COMPARE(item("tracksPage")->property("folder").toString(), QString());
    QCOMPARE(tracks.rowCount(), 1);

    QVERIFY(tracks.createFolder({}, QStringLiteral("Export")));
    QVERIFY(tracks.moveTrack(QStringLiteral("River.gpx"), QStringLiteral("Export")));
    QTRY_VERIFY(item("trackFolder-Export") && item("trackFolder-Export")->isVisible());
    tap("trackFolder-Export");
    QTRY_COMPARE(item("tracksPage")->property("folder").toString(), QStringLiteral("Export"));
    QVERIFY2(chooseFolderAction("exportTrackFolderAction"), "exportTrackFolderAction");
    auto *exportPicker = window->findChild<QObject *>(QStringLiteral("exportSelectedTracksPicker"));
    QVERIFY(exportPicker);
    QTRY_VERIFY(exportPicker->property("visible").toBool());
    QCOMPARE(exportPicker->property("sourceFiles").toStringList(), QStringList{"Export/River.gpx"});
    QVERIFY(QMetaObject::invokeMethod(exportPicker, "reject"));
    QTRY_VERIFY(!exportPicker->property("visible").toBool());
}

void MapViewTest::exportsSelectedTracks()
{
    using namespace MapDownloadFixtures;
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    Favorites favorites(directory.filePath("favorites.gpx"));
    Tracks tracks(directory.filePath("tracks"));
    PlaceBackup backup(favorites, tracks);
    QVERIFY(favorites.add("Old bridge", "Walks", {24.15, 56.93}));
    QVERIFY(tracks.smartFolders()->save({}, "Walks", {{"name", "River"}}));
    QVERIFY(tracks.createFolder({}, "Walks"));
    QVERIFY(tracks.createFolder("Walks", "Spring"));
    QVERIFY(tracks.createFolder({}, "Walks archive"));
    const auto source = QUrl::fromLocalFile(directory.filePath("River.gpx"));
    QVERIFY(writeFile(source.toLocalFile(), waypointGroupGpx));
    QVERIFY(tracks.importGpx(source));
    QVERIFY(tracks.importGpx(source, "Walks/Spring"));
    QVERIFY(tracks.importGpx(source, "Walks archive"));
    const QString nested = QStringLiteral("Walks/Spring/River.gpx");
    QCOMPARE(tracks.filesInFolders({"Walks", "Walks/Spring"}), QStringList{nested});
    QVERIFY(tracks.setAppearance(tracks.rowForFile(nested), "#80665544", "12"));
    QVERIFY(tracks.setShownFiles({"Walks archive/River.gpx"}));
    QVERIFY(!tracks.showFiles({nested, "Missing.gpx"}));
    QCOMPARE(tracks.shownFiles(), QStringList{"Walks archive/River.gpx"});
    QVERIFY(tracks.showFiles({nested, nested}));
    QCOMPARE(tracks.shownFiles(), (QStringList{nested, "Walks archive/River.gpx"}));

    TrackList list;
    list.setTracks(&tracks);
    list.setSearching(true);
    list.setOrganization({{"type", "ACTIVITY"}});
    QCOMPARE(list.groups().size(), 1);
    const auto key = list.groups().first().toMap().value("key").toString();
    QCOMPARE(list.filesInGroups({key, key}), list.fileNames());
    QVERIFY(list.filesInGroups({"missing group"}).isEmpty());

    const auto target = QUrl::fromLocalFile(directory.filePath("selected.osf"));
    QVERIFY(!backup.exportTracks({}, target));
    QVERIFY(!QFile::exists(target.toLocalFile()));
    QVERIFY2(backup.exportTracks({"River.gpx", nested, nested}, target), qPrintable(backup.error()));
    QVERIFY(!backup.exportTracks({nested, "Missing.gpx"}, target));
    Favorites restoredFavorites(directory.filePath("restored/favorites.gpx"));
    Tracks restoredTracks(directory.filePath("restored/tracks"));
    PlaceBackup restored(restoredFavorites, restoredTracks);
    QVERIFY2(restored.importArchive(target), qPrintable(restored.error()));
    QCOMPARE(restoredFavorites.rowCount(), 0);
    QVERIFY(restoredTracks.smartFolders()->names().isEmpty());
    QCOMPARE(restoredTracks.rowCount(), 2);
    QVERIFY(restoredTracks.rowForFile("River.gpx") >= 0);
    QVERIFY(restoredTracks.rowForFile("Walks archive/River.gpx") < 0);
    const int nestedRow = restoredTracks.rowForFile(nested);
    QVERIFY(nestedRow >= 0);
    QCOMPARE(restoredTracks.appearance(nestedRow), tracks.appearance(tracks.rowForFile(nested)));
    QFile original(directory.filePath("tracks/" + nested));
    QFile copy(directory.filePath("restored/tracks/" + nested));
    QVERIFY(original.open(QIODevice::ReadOnly));
    QVERIFY(copy.open(QIODevice::ReadOnly));
    QCOMPARE(copy.readAll(), original.readAll());
    QVERIFY(!backup.exportTracks({nested}, QUrl::fromLocalFile(directory.path())));
    QVERIFY(!backup.error().isEmpty());
}

void MapViewTest::selectsTracksAndFoldersWithTouch()
{
    using namespace MapDownloadFixtures;
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    Favorites favorites(directory.filePath("favorites.gpx"));
    Tracks tracks(directory.filePath("tracks"));
    PlaceBackup backup(favorites, tracks);
    QVERIFY(tracks.createFolder({}, "Trips"));
    QVERIFY(tracks.createFolder("Trips", "Spring"));
    QVERIFY(tracks.createFolder({}, "Archive"));
    const auto source = QUrl::fromLocalFile(directory.filePath("River.gpx"));
    QVERIFY(writeFile(source.toLocalFile(), waypointGroupGpx));
    QVERIFY(tracks.importGpx(source));
    QVERIFY(tracks.importGpx(source, "Trips/Spring"));
    QVERIFY(tracks.importGpx(source, "Archive"));
    QVERIFY(tracks.setShownFiles({"Archive/River.gpx"}));

    QQmlApplicationEngine engine;
    engine.setInitialProperties({{"width", 390}, {"height", 720}, {"tracks", QVariant::fromValue(&tracks)},
                                 {"placeBackup", QVariant::fromValue(&backup)}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window && QTest::qWaitForWindowExposed(window));
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    const auto trigger = [window](const char *name) {
        auto *action = window->findChild<QObject *>(QString::fromLatin1(name));
        QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
    };
    auto *touch = QTest::createTouchDevice();
    const auto tap = [window, touch, &item](const char *name) {
        QTRY_VERIFY2(item(name) && item(name)->isVisible() && item(name)->isEnabled()
                     && window->contentItem()->contains(sceneCenter(item(name))), name);
        window->grabWindow();
        const auto position = sceneCenter(item(name));
        QTest::touchEvent(window, touch).press(0, position, window);
        QTest::touchEvent(window, touch).release(0, position, window);
    };
    trigger("tracksAction");
    QTRY_VERIFY(item("trackFolder-Trips") && item("trackFolder-Trips")->isVisible());
    waitForLayers(window);
    const auto *page = item("tracksPage");
    QVERIFY(page);
    const auto position = sceneCenter(item("trackFolder-Trips"));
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
    tap("selectAllTracks");
    QTRY_COMPARE(page->property("selectionCount").toInt(), 3);
    QVERIFY(item("selectAllTracks")->property("checked").toBool());
    tap("selectAllTracks");
    QTRY_COMPARE(page->property("selectionCount").toInt(), 0);
    QVERIFY(!accessibleFolder->state().checked);
    tap("selectTrackFolder-Trips");
    tap("selectTrack-River.gpx");
    QTRY_COMPARE(page->property("selectionCount").toInt(), 2);
    auto *trackCheck = item("selectTrack-River.gpx");
    QVERIFY(trackCheck);
    auto *accessibleTrack = QAccessible::queryAccessibleInterface(trackCheck);
    QVERIFY(accessibleTrack);
    QCOMPARE(accessibleTrack->role(), QAccessible::CheckBox);
    QCOMPARE(accessibleTrack->text(QAccessible::Name),
             QStringLiteral("Track: %1").arg(item("trackEntry")->property("name").toString()));
    QVERIFY(accessibleTrack->state().checked);
    tap("selectTrack-River.gpx");
    QTRY_VERIFY(!accessibleTrack->state().checked);
    tap("selectTrack-River.gpx");
    QTRY_VERIFY(accessibleTrack->state().checked);
    saveScreenshot(window, QStringLiteral("phone-track-selection.png"));
    trigger("backFromTracksAction");
    QTRY_VERIFY(!page->property("selecting").toBool());
    QCOMPARE(tracks.shownFiles(), QStringList{"Archive/River.gpx"});
    trigger("selectTracksAction");
    QTRY_VERIFY(page->property("selecting").toBool());
    tap("selectTrackFolder-Trips");
    tap("showSelectedTracks");
    QTRY_VERIFY(!page->property("selecting").toBool());
    QCOMPARE(tracks.shownFiles(), (QStringList{"Trips/Spring/River.gpx", "Archive/River.gpx"}));

    trigger("selectTracksAction");
    QTRY_VERIFY(page->property("selecting").toBool());
    tap("selectTrackFolder-Trips");
    tap("selectTrack-River.gpx");
    QTRY_COMPARE(page->property("selectionCount").toInt(), 2);
    auto *menu = window->findChild<QObject *>(QStringLiteral("selectedTracksMenu"));
    QVERIFY(menu);
    tap("selectedTracksOptions");
    QTRY_VERIFY(menu->property("visible").toBool());
    QTRY_VERIFY(item("moveSelectedTracks") && item("moveSelectedTracks")->isVisible());
    tap("moveSelectedTracks");
    auto *destination = item("trackFolderDestination");
    QTRY_VERIFY(destination && destination->isVisible());
    QCOMPARE(destination->property("count").toInt(), 2);
    QVERIFY(destination->setProperty("currentIndex", 1));
    QCOMPARE(destination->property("currentValue").toString(), QStringLiteral("Archive"));
    tap("confirmTrackFolderMove");
    QTRY_VERIFY(item("duplicateTrackMove") && item("duplicateTrackMove")->isVisible());
    saveScreenshot(window, QStringLiteral("phone-track-move-conflict.png"));
    tap("duplicateTrackMove");
    QTRY_VERIFY(!page->property("selecting").toBool());
    QVERIFY(tracks.folders().contains(QStringLiteral("Archive/Trips/Spring")));
    QVERIFY(tracks.rowForFile(QStringLiteral("Archive/River (2).gpx")) >= 0);
    QVERIFY(tracks.rowForFile(QStringLiteral("River.gpx")) < 0);
    QVERIFY(tracks.rowForFile(QStringLiteral("Archive/River.gpx")) >= 0);

    QVERIFY(tracks.importGpx(source));
    trigger("selectTracksAction");
    QTRY_VERIFY(page->property("selecting").toBool());
    auto *files = item("trackFiles");
    QVERIFY(files && QMetaObject::invokeMethod(files, "forceLayout"));
    QVERIFY(QMetaObject::invokeMethod(files, "positionViewAtBeginning"));
    tap("selectTrackFolder-Archive");
    tap("selectTrack-River.gpx");
    QTRY_COMPARE(page->property("selectionCount").toInt(), 2);
    tap("selectedTracksOptions");
    QTRY_VERIFY(item("deleteSelectedTracks") && item("deleteSelectedTracks")->isVisible());
    tap("deleteSelectedTracks");
    QTRY_VERIFY(item("confirmDeleteSelectedTracks") && item("confirmDeleteSelectedTracks")->isVisible());
    QTRY_VERIFY(item("deleteSelectedTracksConfirmationText"));
    QCOMPARE(item("deleteSelectedTracksConfirmationText")->property("text").toString(),
             QStringLiteral("You are about to delete 2 item(s). Continue?"));
    saveScreenshot(window, QStringLiteral("phone-track-delete-selected.png"));
    tap("confirmDeleteSelectedTracks");
    QTRY_VERIFY(!page->property("selecting").toBool());
    QVERIFY(tracks.folders().isEmpty());
    QCOMPARE(tracks.rowCount(), 0);
}

void MapViewTest::resolvesTrackMoveConflicts()
{
    using namespace MapDownloadFixtures;
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QDir root(directory.filePath("tracks"));
    Tracks tracks(root.path());
    QVERIFY(tracks.createFolder({}, "Archive"));
    const auto source = QUrl::fromLocalFile(directory.filePath("River.gpx"));
    QVERIFY(writeFile(source.toLocalFile(), waypointGroupGpx));
    for (const auto &folder : QStringList{{}, "Archive"})
        QVERIFY(tracks.importGpx(source, folder));
    QVERIFY(tracks.importGpx(source, "Archive"));
    QVERIFY(!tracks.hasMoveConflict("River.gpx", {}));
    QVERIFY(tracks.hasMoveConflict("River.gpx", "Archive"));
    QVERIFY(!tracks.moveTrack("River.gpx", "Archive"));
    QVERIFY2(tracks.moveTrack("River.gpx", "Archive", Tracks::DuplicateTrack), qPrintable(tracks.error()));
    QVERIFY(root.exists("Archive/River (3).gpx"));
    QVERIFY(!root.exists("River.gpx"));

    QVERIFY(tracks.importGpx(source));
    const int row = tracks.rowForFile("River.gpx");
    QVERIFY(tracks.setAppearance(row, "#ff123456", "12"));
    QVERIFY(tracks.setShown(row, false));
    QByteArray replacement = waypointGroupGpx;
    replacement.replace("Walks", "Hikes");
    const auto destination = root.filePath("Archive/River.gpx");
    QVERIFY(writeFile(destination, replacement));
    const auto settings = root.filePath("selection.ini");
    QVERIFY(QFile::rename(settings, settings + ".saved"));
    QVERIFY(QDir().mkdir(settings));
    QVERIFY(!tracks.moveTrack("River.gpx", "Archive", Tracks::ReplaceTrack));
    QCOMPARE(tracks.rowForFile("River.gpx"), row);
    QVERIFY(root.exists("River.gpx"));
    QFile destinationFile(destination);
    QVERIFY(destinationFile.open(QIODevice::ReadOnly));
    QCOMPARE(destinationFile.readAll(), replacement);
    destinationFile.close();
    QVERIFY(QDir().rmdir(settings));
    QVERIFY(QFile::rename(settings + ".saved", settings));

    QSignalSpy removed(&tracks, &Tracks::trackRemoved);
    QSignalSpy relocated(&tracks, &Tracks::tracksRelocated);
    QVERIFY2(tracks.moveTrack("River.gpx", "Archive", Tracks::ReplaceTrack), qPrintable(tracks.error()));
    QCOMPARE(removed.size(), 1);
    QCOMPARE(removed.first().first().toString(), QStringLiteral("Archive/River.gpx"));
    QCOMPARE(relocated.size(), 1);
    QCOMPARE(tracks.rowForFile("River.gpx"), -1);
    QCOMPARE(tracks.rowCount(), 3);
    Tracks reopened(root.path());
    const int moved = reopened.rowForFile("Archive/River.gpx");
    QVERIFY(moved >= 0);
    QVERIFY(!reopened.isShown(moved));
    QCOMPARE(reopened.appearance(moved), tracks.appearance(tracks.rowForFile("Archive/River.gpx")));
    QVERIFY(!reopened.removeTrackFile("Missing.gpx"));
    QCOMPARE(reopened.rowCount(), 3);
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
    const auto hill = QDir(library).filePath("Hill.gpx");
    const auto broken = QByteArrayLiteral("<gpx><metadata><extensions><activity>broken");
    QVERIFY(writeFile(hill, broken));
    QVERIFY(!reopened.setActivity("Hill.gpx", "car"));
    QCOMPARE(reopened.activity(reopened.rowForFile("Hill.gpx")), QStringLiteral("hiking"));
    QFile brokenFile(hill);
    QVERIFY(brokenFile.open(QIODevice::ReadOnly));
    QCOMPARE(brokenFile.readAll(), broken);

    // Android also reads metadata after other root children. Updating it must
    // not insert a second metadata element or disturb unrelated extensions.
    const auto late = directory.filePath("late.gpx");
    QVERIFY(writeFile(late, R"(<gpx xmlns="http://www.topografix.com/GPX/1/1" xmlns:x="urn:custom" xmlns:o="https://osmand.net"><wpt lat="1" lon="2"/><metadata><extensions><x:activity>keep</x:activity><o:activity>hiking</o:activity></extensions></metadata><extensions><x:data>root</x:data></extensions></gpx>)"));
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
    engine.setInitialProperties({{"width", 390}, {"height", 720}, {"tracks", QVariant::fromValue(&tracks)}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    if (window && qEnvironmentVariableIsSet("OSMLIN_TEST_MAXIMIZED"))
        window->showMaximized();
    QVERIFY(window && QTest::qWaitForWindowActive(window));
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
        QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
    };
    const auto selectAll = [&] {
        QTRY_VERIFY(item("tracksPage") && !item("tracksPage")->property("selecting").toBool());
        QTRY_VERIFY(!window->findChild<QObject *>(QStringLiteral("batchTrackAppearance"))
                    || !window->findChild<QObject *>(QStringLiteral("batchTrackAppearance"))->property("visible").toBool());
        waitForLayers(window);
        trigger("selectTracksAction");
        QTRY_VERIFY(item("selectAllTracks") && item("selectAllTracks")->isVisible());
        QTRY_VERIFY(window->contentItem()->contains(sceneCenter(item("selectAllTracks"))));
        // Wait for the newly inserted selection toolbar to reach a rendered frame.
        window->grabWindow();
        tap(sceneCenter(item("selectAllTracks")));
        QTRY_COMPARE(item("tracksPage")->property("selectionCount").toInt(), 2);
    };
    trigger("tracksAction");
    waitForLayers(window);
    QTRY_VERIFY(item("trackEntry") && item("trackEntry")->isVisible());
    tap(item("trackEntry")->mapToScene(QPointF(40, item("trackEntry")->height() / 2)).toPoint());
    QTRY_VERIFY(item("editTrackActivity") && item("editTrackActivity")->isVisible());
    waitForLayers(window);
    tap(sceneCenter(item("editTrackActivity")));
    QTRY_VERIFY(item("searchTrackActivities") && item("searchTrackActivities")->isVisible());
    QTRY_VERIFY(item("searchTrackActivities")->hasActiveFocus());
    QVERIFY(item("searchTrackActivities")->setProperty("text", QStringLiteral("no such activity xyz")));
    QTRY_VERIFY(item("noTrackActivities") && item("noTrackActivities")->isVisible());
    QTest::keyClick(window, Qt::Key_Down);
    QVERIFY(item("searchTrackActivities")->hasActiveFocus());
    QVERIFY(item("searchTrackActivities")->setProperty("text", QString()));
    auto *activityResults = item("trackActivityResults");
    QTRY_VERIFY(activityResults && activityResults->property("count").toInt() > 1);
    QTest::keyClick(window, Qt::Key_Down);
    QTRY_VERIFY(activityResults->hasActiveFocus());
    QCOMPARE(activityResults->property("currentIndex").toInt(), 0);
    QTest::keyClick(window, Qt::Key_Down);
    QTRY_COMPARE(activityResults->property("currentIndex").toInt(), 1);
    QTest::keyClick(window, Qt::Key_Up);
    QTRY_COMPARE(activityResults->property("currentIndex").toInt(), 0);
    QTest::keyClick(window, Qt::Key_Up);
    QTRY_VERIFY(item("searchTrackActivities")->hasActiveFocus());
    QVERIFY(item("searchTrackActivities")->setProperty("text", QStringLiteral("Hiking")));
    QTRY_VERIFY(item("trackActivity-hiking") && item("trackActivity-hiking")->isVisible());
    saveScreenshot(window, QStringLiteral("phone-track-activity.png"));
    item("searchTrackActivities")->forceActiveFocus();
    QTest::keyClick(window, Qt::Key_Down);
    QTest::keyClick(window, Qt::Key_Return);
    QTRY_COMPARE(tracks.activity(tracks.rowForFile("River.gpx")), QStringLiteral("hiking"));
    QCOMPARE(item("editTrackActivity")->property("text").toString(), QStringLiteral("Activity: Hiking"));
    QTRY_VERIFY(!item("searchTrackActivities") || !item("searchTrackActivities")->isVisible());
    trigger("closeTrackOverviewAction");
    QTRY_VERIFY(!item("editTrackActivity") || !item("editTrackActivity")->isVisible());
    waitForLayers(window);

    trigger("selectTracksAction");
    QTRY_VERIFY(item("selectAllTracks") && item("selectAllTracks")->isVisible());
    QTRY_VERIFY(window->contentItem()->contains(sceneCenter(item("selectAllTracks"))));
    window->grabWindow();
    tap(sceneCenter(item("selectAllTracks")));
    QTRY_COMPARE(item("tracksPage")->property("selectionCount").toInt(), 2);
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
    saveScreenshot(window, QStringLiteral("phone-batch-track-appearance.png"));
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
        auto *toggle = item(entry.first);
        auto *control = item(entry.second);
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
    QTRY_COMPARE(tracks.appearance(tracks.rowForFile("Trips/River.gpx")).value("width").toString(),
                 QStringLiteral("7"));
    QCOMPARE(tracks.appearance(tracks.rowForFile("River.gpx")).value("width").toString(), QStringLiteral("7"));
    Tracks reopened(directory.filePath("tracks"));
    for (const auto &file : {QStringLiteral("River.gpx"), QStringLiteral("Trips/River.gpx")}) {
        const auto appearance = reopened.appearance(reopened.rowForFile(file));
        QCOMPARE(appearance.value("width").toString(), QStringLiteral("7"));
        QVERIFY(appearance.value("showArrows").toBool());
        QVERIFY(!appearance.value("showStartFinish").toBool());
        QCOMPARE(appearance.value("lineStyle").toString(), QStringLiteral("solid"));
        QCOMPARE(appearance.value("visualization").toString(), QStringLiteral("fixed_height"));
        QCOMPARE(appearance.value("fixedHeight").toDouble(), 1001.0);
        QCOMPARE(appearance.value("exaggeration").toDouble(), 1.1);
        QCOMPARE(appearance.value("linePosition").toString(), QStringLiteral("top"));
        QCOMPARE(appearance.value("wallColor").toString(), QStringLiteral("none"));
        QCOMPARE(appearance.value("gradientPalette").toString(), QStringLiteral("test"));
        QCOMPARE(appearance.value("coloring").toString(), QStringLiteral("elevation"));
        const auto splitOptions = reopened.splitOptions(reopened.rowForFile(file));
        QCOMPARE(splitOptions.value("type").toString(), QStringLiteral("distance"));
        QCOMPARE(splitOptions.value("interval").toDouble(), 1001.0);
    }
    selectAll();
    tap(sceneCenter(item("selectedTracksOptions")));
    QTRY_VERIFY(item("setSelectedTrackAppearance") && item("setSelectedTrackAppearance")->isVisible());
    tap(sceneCenter(item("setSelectedTrackAppearance")));
    QTRY_VERIFY(item("batchTrackColoring") && item("batchTrackColoring")->isVisible());
    tap(sceneCenter(item("batchTrackColoring")));
    QTRY_VERIFY(item("batchTrackColoring-routeInfo_surface") && item("batchTrackColoring-routeInfo_surface")->isVisible());
    tap(sceneCenter(item("batchTrackColoring-routeInfo_surface")));
    QTRY_COMPARE(item("batchTrackColoring")->property("currentValue").toString(), QStringLiteral("routeInfo_surface"));
    saveScreenshot(window, QStringLiteral("phone-batch-track-surface.png"));
    auto *surfaceScroll = item("batchTrackAppearanceScroll");
    QVERIFY(surfaceScroll);
    auto *surfaceFlick = surfaceScroll->property("contentItem").value<QQuickItem *>();
    QVERIFY(surfaceFlick);
    surfaceFlick->setProperty("contentY", surfaceFlick->property("contentHeight").toReal() - surfaceFlick->height());
    QTRY_VERIFY(window->contentItem()->contains(sceneCenter(item("applyBatchTrackAppearance"))));
    tap(sceneCenter(item("applyBatchTrackAppearance")));
    QTRY_COMPARE(tracks.appearance(tracks.rowForFile("River.gpx")).value("coloring").toString(), QStringLiteral("routeInfo_surface"));
    Tracks surfaceReopened(directory.filePath("tracks"));
    for (const auto &file : {QStringLiteral("River.gpx"), QStringLiteral("Trips/River.gpx")}) {
        const auto appearance = surfaceReopened.appearance(surfaceReopened.rowForFile(file));
        QCOMPARE(appearance.value("coloring").toString(), QStringLiteral("routeInfo_surface"));
        QCOMPARE(appearance.value("width").toString(), QStringLiteral("7"));
        QCOMPARE(appearance.value("gradientPalette").toString(), QStringLiteral("test"));
    }
    selectAll();
    tap(sceneCenter(item("selectedTracksOptions")));
    QTRY_VERIFY(item("setSelectedTrackAppearance") && item("setSelectedTrackAppearance")->isVisible());
    tap(sceneCenter(item("setSelectedTrackAppearance")));
    QTRY_VERIFY(item("batchTrackColoring") && item("batchTrackColoring")->isVisible());
    tap(sceneCenter(item("batchTrackColoring")));
    QTRY_VERIFY(item("batchTrackColoring-routeInfo_smoothness") && item("batchTrackColoring-routeInfo_smoothness")->isVisible());
    tap(sceneCenter(item("batchTrackColoring-routeInfo_smoothness")));
    QTRY_COMPARE(item("batchTrackColoring")->property("currentValue").toString(), QStringLiteral("routeInfo_smoothness"));
    saveScreenshot(window, QStringLiteral("phone-batch-track-smoothness.png"));
    auto *smoothScroll = item("batchTrackAppearanceScroll");
    QVERIFY(smoothScroll);
    auto *smoothFlick = smoothScroll->property("contentItem").value<QQuickItem *>();
    QVERIFY(smoothFlick);
    smoothFlick->setProperty("contentY", smoothFlick->property("contentHeight").toReal() - smoothFlick->height());
    QTRY_VERIFY(window->contentItem()->contains(sceneCenter(item("applyBatchTrackAppearance"))));
    tap(sceneCenter(item("applyBatchTrackAppearance")));
    QTRY_COMPARE(tracks.appearance(tracks.rowForFile("Trips/River.gpx")).value("coloring").toString(),
                 QStringLiteral("routeInfo_smoothness"));
    QVERIFY(tracks.setBatchAppearance({"River.gpx"}, {{"coloring", "routeInfo_roadClass"}}));
    Tracks typesReopened(directory.filePath("tracks"));
    QCOMPARE(typesReopened.appearance(typesReopened.rowForFile("River.gpx")).value("coloring").toString(),
             QStringLiteral("routeInfo_roadClass"));
    QCOMPARE(typesReopened.appearance(typesReopened.rowForFile("Trips/River.gpx")).value("coloring").toString(),
             QStringLiteral("routeInfo_smoothness"));
    selectAll();
    tap(sceneCenter(item("selectedTracksOptions")));
    QTRY_VERIFY(item("setSelectedTrackAppearance") && item("setSelectedTrackAppearance")->isVisible());
    tap(sceneCenter(item("setSelectedTrackAppearance")));
    QTRY_VERIFY(item("batchTrackColoring") && item("batchTrackColoring")->isVisible());
    tap(sceneCenter(item("batchTrackColoring")));
    QTRY_VERIFY(item("batchTrackColoring-routeInfo_tracktype") && item("batchTrackColoring-routeInfo_tracktype")->isVisible());
    tap(sceneCenter(item("batchTrackColoring-routeInfo_tracktype")));
    QTRY_COMPARE(item("batchTrackColoring")->property("currentValue").toString(), QStringLiteral("routeInfo_tracktype"));
    saveScreenshot(window, QStringLiteral("phone-batch-track-firmness.png"));
    auto *firmScroll = item("batchTrackAppearanceScroll");
    QVERIFY(firmScroll);
    auto *firmFlick = firmScroll->property("contentItem").value<QQuickItem *>();
    QVERIFY(firmFlick);
    firmFlick->setProperty("contentY", firmFlick->property("contentHeight").toReal() - firmFlick->height());
    QTRY_VERIFY(window->contentItem()->contains(sceneCenter(item("applyBatchTrackAppearance"))));
    tap(sceneCenter(item("applyBatchTrackAppearance")));
    QTRY_COMPARE(tracks.appearance(tracks.rowForFile("River.gpx")).value("coloring").toString(),
                 QStringLiteral("routeInfo_tracktype"));
    Tracks firmReopened(directory.filePath("tracks"));
    for (const auto &file : {QStringLiteral("River.gpx"), QStringLiteral("Trips/River.gpx")}) {
        const auto appearance = firmReopened.appearance(firmReopened.rowForFile(file));
        QCOMPARE(appearance.value("coloring").toString(), QStringLiteral("routeInfo_tracktype"));
        QCOMPARE(appearance.value("width").toString(), QStringLiteral("7"));
    }
    selectAll();
    tap(sceneCenter(item("selectedTracksOptions")));
    QTRY_VERIFY(item("setSelectedTrackAppearance") && item("setSelectedTrackAppearance")->isVisible());
    tap(sceneCenter(item("setSelectedTrackAppearance")));
    QTRY_VERIFY(item("batchTrackColoring") && item("batchTrackColoring")->isVisible());
    tap(sceneCenter(item("batchTrackColoring")));
    QTRY_VERIFY(item("batchTrackColoring-routeInfo_winter_ice_road")
                && item("batchTrackColoring-routeInfo_winter_ice_road")->isVisible());
    tap(sceneCenter(item("batchTrackColoring-routeInfo_winter_ice_road")));
    QTRY_COMPARE(item("batchTrackColoring")->property("currentValue").toString(), QStringLiteral("routeInfo_winter_ice_road"));
    saveScreenshot(window, QStringLiteral("phone-batch-track-winter.png"));
    auto *winterScroll = item("batchTrackAppearanceScroll");
    QVERIFY(winterScroll);
    auto *winterFlick = winterScroll->property("contentItem").value<QQuickItem *>();
    QVERIFY(winterFlick);
    winterFlick->setProperty("contentY", winterFlick->property("contentHeight").toReal() - winterFlick->height());
    QTRY_VERIFY(window->contentItem()->contains(sceneCenter(item("applyBatchTrackAppearance"))));
    tap(sceneCenter(item("applyBatchTrackAppearance")));
    QTRY_COMPARE(tracks.appearance(tracks.rowForFile("River.gpx")).value("coloring").toString(),
                 QStringLiteral("routeInfo_winter_ice_road"));
    Tracks winterReopened(directory.filePath("tracks"));
    for (const auto &file : {QStringLiteral("River.gpx"), QStringLiteral("Trips/River.gpx")}) {
        const auto appearance = winterReopened.appearance(winterReopened.rowForFile(file));
        QCOMPARE(appearance.value("coloring").toString(), QStringLiteral("routeInfo_winter_ice_road"));
        QCOMPARE(appearance.value("width").toString(), QStringLiteral("7"));
    }
    QVERIFY(QFile::remove(directory.filePath("tracks/selection.ini")));
    QVERIFY(QDir().mkdir(directory.filePath("tracks/selection.ini")));
    QVERIFY(!tracks.setBatchAppearance({"River.gpx", "Trips/River.gpx"}, {{"coloring", "routeInfo_surface"}}));
    QCOMPARE(tracks.appearance(tracks.rowForFile("River.gpx")).value("coloring").toString(),
             QStringLiteral("routeInfo_winter_ice_road"));
    QCOMPARE(tracks.appearance(tracks.rowForFile("Trips/River.gpx")).value("coloring").toString(),
             QStringLiteral("routeInfo_winter_ice_road"));
}

void MapViewTest::persistsTrackVisibilitySelection()
{
    using namespace MapDownloadFixtures;
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto root = directory.filePath(QStringLiteral("tracks"));
    Tracks tracks(root);
    for (const auto &name : {QStringLiteral("River.gpx"), QStringLiteral("Coast.gpx")}) {
        const auto source = directory.filePath(name);
        QVERIFY(writeFile(source, waypointGroupGpx));
        QVERIFY(tracks.importGpx(QUrl::fromLocalFile(source)));
    }

    QSignalSpy changed(&tracks, &Tracks::visibilityChanged);
    QVERIFY(!tracks.setShownFiles({"missing.gpx"}));
    QCOMPARE(changed.count(), 0);
    QCOMPARE(tracks.shownFiles().size(), 2);
    const auto selection = QDir(root).filePath(QStringLiteral("selection.ini"));
    QVERIFY(QDir().mkdir(selection));
    QVERIFY(!tracks.setShownFiles({"River.gpx"}));
    QVERIFY(!tracks.error().isEmpty());
    QCOMPARE(changed.count(), 0);
    QCOMPARE(tracks.shownFiles().size(), 2);
    QVERIFY(QDir().rmdir(selection));
    QVERIFY(tracks.setShownFiles({"River.gpx", "River.gpx"}));
    QCOMPARE(changed.count(), 1);
    QCOMPARE(tracks.shownFiles(), QStringList{"River.gpx"});
    QVERIFY(tracks.setShownFiles({"River.gpx"}));
    QCOMPARE(changed.count(), 1);
    Tracks restarted(root);
    QCOMPARE(restarted.shownFiles(), QStringList{"River.gpx"});
}

void MapViewTest::stagesTrackVisibilityWithTouch()
{
    using namespace MapDownloadFixtures;
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    Tracks tracks(directory.filePath(QStringLiteral("tracks")));
    const auto river = directory.filePath(QStringLiteral("River.gpx"));
    const auto coast = directory.filePath(QStringLiteral("Coast.gpx"));
    QVERIFY(writeFile(river, waypointGroupGpx));
    QVERIFY(writeFile(coast, waypointGroupGpx));
    QVERIFY(tracks.createFolder({}, "Hikes"));
    QVERIFY(tracks.importGpx(QUrl::fromLocalFile(river), "Hikes"));
    QVERIFY(tracks.importGpx(QUrl::fromLocalFile(coast)));
    QVERIFY(tracks.setShownFiles({"Coast.gpx"}));

    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                 {QStringLiteral("tracks"), QVariant::fromValue(&tracks)}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window && QTest::qWaitForWindowExposed(window));
    QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject *>(QStringLiteral("tracksAction")), "trigger"));
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    auto *touch = QTest::createTouchDevice();
    const auto tap = [window, touch, &item](const char *name) {
        auto *control = item(name);
        QVERIFY2(control && control->isVisible(), name);
        const auto position = sceneCenter(control);
        QTest::touchEvent(window, touch).press(0, position, window);
        QTest::touchEvent(window, touch).release(0, position, window);
    };
    QTRY_VERIFY(item("tracksOnMap") && item("tracksOnMap")->isVisible());
    waitForLayers(window);
    tap("tracksOnMap");
    auto *dialog = window->findChild<QObject *>(QStringLiteral("trackVisibilityDialog"));
    QVERIFY(dialog);
    QTRY_VERIFY(dialog->property("opened").toBool());
    QTRY_COMPARE(item("visibilityTrackList")->property("count").toInt(), 1);
    tap("stageAllTrackVisibility");
    QCOMPARE(tracks.shownFiles(), QStringList{"Coast.gpx"});
    tap("cancelTrackVisibility");
    QTRY_VERIFY(!dialog->property("visible").toBool());
    QCOMPARE(tracks.shownFiles(), QStringList{"Coast.gpx"});

    tap("tracksOnMap");
    QTRY_VERIFY(dialog->property("opened").toBool());
    tap("allVisibilityTracksTab");
    QTRY_COMPARE(item("visibilityTrackList")->property("count").toInt(), 2);
    QTRY_VERIFY(item("stageTrackVisibility-Hikes/River.gpx"));
    auto *riverCheck = QAccessible::queryAccessibleInterface(item("stageTrackVisibility-Hikes/River.gpx"));
    auto *coastCheck = QAccessible::queryAccessibleInterface(item("stageTrackVisibility-Coast.gpx"));
    QVERIFY(riverCheck && coastCheck);
    QCOMPARE(riverCheck->role(), QAccessible::CheckBox);
    QCOMPARE(riverCheck->text(QAccessible::Name), QStringLiteral("Show track on map: Hikes/River.gpx"));
    QCOMPARE(coastCheck->role(), QAccessible::CheckBox);
    QCOMPARE(coastCheck->text(QAccessible::Name),
             QStringLiteral("Show track on map: %1").arg(item("stageTrackVisibility-Coast.gpx")->property("text").toString()));
    QVERIFY(!riverCheck->state().checked);
    QVERIFY(coastCheck->state().checked);
    tap("stageTrackVisibility-Hikes/River.gpx");
    tap("stageTrackVisibility-Coast.gpx");
    QTRY_VERIFY(riverCheck->state().checked);
    QTRY_VERIFY(!coastCheck->state().checked);
    QCOMPARE(tracks.shownFiles(), QStringList{"Coast.gpx"});
    saveScreenshot(window, QStringLiteral("phone-tracks-on-map.png"));
    const auto selection = directory.filePath(QStringLiteral("tracks/selection.ini"));
    const auto parkedSelection = directory.filePath(QStringLiteral("tracks/selection.ini.parked"));
    QVERIFY(QFile::rename(selection, parkedSelection));
    QVERIFY(QDir().mkdir(selection));
    tap("applyTrackVisibility");
    auto *visibilityError = item("trackVisibilityError");
    QTRY_VERIFY(visibilityError && visibilityError->isVisible());
    auto *accessibleVisibilityError = QAccessible::queryAccessibleInterface(visibilityError);
    QVERIFY(accessibleVisibilityError);
    QCOMPARE(accessibleVisibilityError->role(), QAccessible::AlertMessage);
    QCOMPARE(accessibleVisibilityError->text(QAccessible::Name), tracks.error());
    QCOMPARE(tracks.shownFiles(), QStringList{"Coast.gpx"});
    QVERIFY(dialog->property("opened").toBool());
    QVERIFY(QDir().rmdir(selection));
    QVERIFY(QFile::rename(parkedSelection, selection));
    tap("applyTrackVisibility");
    QTRY_VERIFY(!dialog->property("visible").toBool());
    QCOMPARE(tracks.shownFiles(), QStringList{"Hikes/River.gpx"});

    QVERIFY(tracks.setShownFiles({"Coast.gpx"}));
    tap("trackFolder-Hikes");
    tap("manageTrackFolders");
    QTRY_VERIFY(item("showTrackFolderOnMap") && item("showTrackFolderOnMap")->isVisible());
    tap("showTrackFolderOnMap");
    QTRY_VERIFY(dialog->property("opened").toBool());
    QTRY_COMPARE(item("visibilityTrackList")->property("count").toInt(), 1);
    QTRY_VERIFY(item("stageTrackVisibility-Hikes/River.gpx")
                && item("stageTrackVisibility-Hikes/River.gpx")->property("checked").toBool());
    QCOMPARE(tracks.shownFiles(), QStringList{"Coast.gpx"});
    tap("applyTrackVisibility");
    QTRY_VERIFY(!dialog->property("visible").toBool());
    QCOMPARE(tracks.shownFiles().size(), 2);

    // Populate the scrollable list after checking the two-track interaction.
    for (int i = 0; i < 20; ++i) {
        const auto extra = directory.filePath(QStringLiteral("Track%1.gpx").arg(i, 2, 10, QLatin1Char('0')));
        QVERIFY(writeFile(extra, waypointGroupGpx));
        QVERIFY(tracks.importGpx(QUrl::fromLocalFile(extra), "Hikes"));
    }
    const QStringList shownBeforeScroll{"Coast.gpx", "Hikes/River.gpx"};
    QVERIFY(tracks.setShownFiles(shownBeforeScroll));
    const auto shownBeforeCancel = tracks.shownFiles();

    tap("manageTrackFolders");
    QTRY_VERIFY(item("showTrackFolderOnMap") && item("showTrackFolderOnMap")->isVisible());
    tap("showTrackFolderOnMap");
    QTRY_VERIFY(dialog->property("opened").toBool());
    QTRY_VERIFY(item("visibilityTrackList"));
    auto *visibilityList = item("visibilityTrackList");
    QTRY_COMPARE(visibilityList->property("count").toInt(), 21);
    QTRY_VERIFY(visibilityList->property("contentHeight").toReal() > visibilityList->height());
    saveScreenshot(window, QStringLiteral("track-visibility-initial.png"));

    const QPoint start = visibilityList->mapToScene(
        QPointF(visibilityList->width() / 2, visibilityList->height() * 0.8)).toPoint();
    const QPoint end = visibilityList->mapToScene(
        QPointF(visibilityList->width() / 2, visibilityList->height() * 0.2)).toPoint();
    const auto atEnd = [visibilityList] { return visibilityList->property("atYEnd").toBool(); };
    for (int swipe = 0; swipe < 12 && !atEnd(); ++swipe) {
        QTest::touchEvent(window, touch).press(0, start, window);
        for (int step = 1; step <= 8; ++step) {
            QTest::qWait(30);
            QTest::touchEvent(window, touch).move(0, start + (end - start) * step / 8, window);
        }
        QTest::touchEvent(window, touch).release(0, end, window);
        QTRY_VERIFY(!visibilityList->property("moving").toBool());
    }
    QVERIFY(atEnd());
    saveScreenshot(window, QStringLiteral("track-visibility-scrolled.png"));
    tap("cancelTrackVisibility");
    QTRY_VERIFY(!dialog->property("visible").toBool());
    QCOMPARE(tracks.shownFiles(), shownBeforeCancel);
}
