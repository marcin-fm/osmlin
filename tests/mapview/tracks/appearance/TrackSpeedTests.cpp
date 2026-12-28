#include "MapViewTest.h"
#include "TrackRouteInfoTest.h"
#include "mapview/tracks/TrackBackupExportTest.h"
#include "fixtures/MapDownloadFixtures.h"
#include "map/MapView.h"
#include "mapview/MainWindow.h"
#include "mapview/TestSupport.h"
#include "tracks/Tracks.h"

#include <QByteArray>
#include <QDir>
#include <QFile>
#include <QMap>
#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QTemporaryDir>
#include <QUrl>
#include <QVariant>
#include <QXmlStreamReader>
#include <QtTest>

using namespace MapViewTestSupport;

void MapViewTest::speedGradientPersistence()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto tracksPath = directory.filePath("tracks");
    const auto palettePath = directory.filePath("color-palette");
    QVERIFY(QDir().mkpath(tracksPath));
    QVERIFY(QDir().mkpath(palettePath));
    const QByteArray gpx = "<gpx version=\"1.1\"><trk><trkseg>"
        "<trkpt lat=\"56\" lon=\"24\"><time>2020-01-01T00:00:00Z</time></trkpt>"
        "<trkpt lat=\"56\" lon=\"24.001\"><time>2020-01-01T00:00:10Z</time></trkpt>"
        "<trkpt lat=\"56\" lon=\"24.003\"><time>2020-01-01T00:00:20Z</time></trkpt>"
        "</trkseg></trk></gpx>";
    QVERIFY(MapDownloadFixtures::writeFile(QDir(tracksPath).filePath("speed.gpx"), gpx));
    Tracks tracks(tracksPath);
    const int row = tracks.rowForFile("speed.gpx");
    QVERIFY(row >= 0);
    QVERIFY(tracks.setShown(row, true));
    QVERIFY(!tracks.setGradientAppearance(row, {}, {}, "invalid"));
    QVERIFY(tracks.setGradientAppearance(row, "#d00d0d", "bold", "speed"));
    const auto segments = tracks.visibleSegments();
    QCOMPARE(segments.size(), 1);
    QCOMPARE(segments.first().colors.size(), segments.first().points.size());
    QCOMPARE(segments.first().colors.first(), quint32(0xffc8c8c8));
    QCOMPARE(segments.first().colors.last(), quint32(0xfff3374d));
    Tracks reopened(tracksPath);
    const int restored = reopened.rowForFile("speed.gpx");
    QCOMPARE(reopened.appearance(restored).value("coloring").toString(), QStringLiteral("speed"));
    QCOMPARE(reopened.visibleSegments().first().colors, segments.first().colors);
    QVERIFY(MapDownloadFixtures::writeFile(QDir(palettePath).filePath("route_speed_custom.txt"),
                                           "0,0,0,255\n1,255,255,0\n"));
    QVERIFY(reopened.setBatchAppearance({"speed.gpx"}, {{"gradientPalette", "custom"}}));
    const auto customSegments = reopened.visibleSegments();
    QCOMPARE(customSegments.size(), 1);
    QCOMPARE(customSegments.first().colors.size(), customSegments.first().points.size());
    QCOMPARE(customSegments.first().colors.first(), quint32(0xffc8c8c8));
    QCOMPARE(customSegments.first().colors.last(), quint32(0xffffff00));
    QVERIFY(customSegments.first().colors != segments.first().colors);
    Tracks customReopened(tracksPath);
    const int customRow = customReopened.rowForFile("speed.gpx");
    QCOMPARE(customReopened.appearance(customRow).value("gradientPalette").toString(), QStringLiteral("custom"));
    const auto reopenedCustomSegments = customReopened.visibleSegments();
    QCOMPARE(reopenedCustomSegments.size(), 1);
    QCOMPARE(reopenedCustomSegments.first().colors.size(), reopenedCustomSegments.first().points.size());
    QCOMPARE(reopenedCustomSegments.first().colors, customSegments.first().colors);
    QVERIFY(QFile::remove(QDir(palettePath).filePath("route_speed_custom.txt")));
    Tracks paletteRemovedReopened(tracksPath);
    const int paletteRemovedRow = paletteRemovedReopened.rowForFile("speed.gpx");
    QCOMPARE(paletteRemovedReopened.appearance(paletteRemovedRow).value("gradientPalette").toString(),
             QStringLiteral("custom"));
    const auto builtInSegments = paletteRemovedReopened.visibleSegments();
    QCOMPARE(builtInSegments.size(), 1);
    QCOMPARE(builtInSegments.first().colors.size(), builtInSegments.first().points.size());
    QCOMPARE(builtInSegments.first().colors.first(), quint32(0xffc8c8c8));
    QCOMPARE(builtInSegments.first().colors.last(), quint32(0xfff3374d));
    QCOMPARE(builtInSegments.first().colors, segments.first().colors);
    QVERIFY(!reopened.setBatchAppearance({"speed.gpx", "missing.gpx"}, {{"width", "thin"}}));
    QCOMPARE(reopened.appearance(restored).value("width").toString(), QStringLiteral("bold"));
    QVERIFY(!reopened.setBatchAppearance({"speed.gpx"}, {{"width", "100"}}));
    QVERIFY(!reopened.setBatchAppearance({"speed.gpx"}, {{"showArrows", "true"}}));
    QVERIFY(reopened.setBatchAppearance({"speed.gpx"}, {{"showArrows", true}}));
    QVERIFY(reopened.visibleSegments().first().showArrows);
    QVERIFY(Tracks(tracksPath).visibleSegments().first().showArrows);
    QVERIFY(!reopened.setBatchAppearance({"speed.gpx", "missing.gpx"}, {{"showStartFinish", false}}));
    QVERIFY(reopened.visibleSegments().first().start);
    QVERIFY(reopened.visibleSegments().first().finish);
    QVERIFY(reopened.setBatchAppearance({"speed.gpx"}, {{"showStartFinish", false},
        {"visualization", "speed"}, {"lineStyle", "dashed"}, {"linePosition", "top_bottom"}, {"wallColor", "solid"},
        {"exaggeration", 2.0}, {"fixedHeight", 200.0}}));
    const auto styled = Tracks(tracksPath).visibleSegments().first();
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
    QCOMPARE(Tracks(tracksPath).splitOptions(restored).value("interval").toDouble(), 1000.0);
    QVERIFY(reopened.setBatchAppearance({"speed.gpx", "speed.gpx"}, {{"width", "thin"}}));
    QCOMPARE(reopened.appearance(restored).value("coloring").toString(), QStringLiteral("speed"));
    QCOMPARE(reopened.appearance(restored).value("color").toString(), QStringLiteral("#d00d0d"));
    QCOMPARE(Tracks(tracksPath).appearance(restored).value("width").toString(), QStringLiteral("thin"));
    QVERIFY(reopened.setBatchAppearance({"speed.gpx"}, {{"coloring", ""}}));
    QCOMPARE(reopened.appearance(restored).value("coloring").toString(), QString());
    QVERIFY(reopened.setAppearance(restored, {}, {}));
    QVERIFY(reopened.visibleSegments().first().colors.isEmpty());
    QVERIFY(reopened.visibleSegments().first().showArrows);
    QVERIFY(reopened.setBatchAppearance({"speed.gpx"}, {{"showArrows", false}}));
    QVERIFY(!Tracks(tracksPath).visibleSegments().first().showArrows);
    QFile file(QDir(tracksPath).filePath("speed.gpx"));
    QVERIFY(file.open(QIODevice::ReadOnly));
    QCOMPARE(file.readAll(), gpx);
}

void TrackBackupExportTest::exportsStyledTrackWithoutChangingSource()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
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
    Tracks imported(importedRoot);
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
}

void TrackRouteInfoTest::preservesSurfaceColoringAcrossWidthEditAndExport()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QByteArray routeInfoGpx = "<gpx version=\"1.1\"><extensions><coloring_type>route_info_surface</coloring_type></extensions>"
        "<trk><trkseg><trkpt lat=\"0\" lon=\"0\"/><trkpt lat=\"0\" lon=\"0.01\"/></trkseg></trk></gpx>";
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
}

static void writeSpeedSample(const QTemporaryDir &directory)
{
    const QByteArray gpx = "<gpx version=\"1.1\"><trk><trkseg>"
        "<trkpt lat=\"56\" lon=\"24\"><time>2020-01-01T00:00:00Z</time></trkpt>"
        "<trkpt lat=\"56\" lon=\"24.001\"><time>2020-01-01T00:00:10Z</time></trkpt>"
        "<trkpt lat=\"56\" lon=\"24.003\"><time>2020-01-01T00:00:20Z</time></trkpt>"
        "</trkseg></trk></gpx>";
    QVERIFY(MapDownloadFixtures::writeFile(directory.filePath("speed.gpx"), gpx));
}

static void chooseSpeedColoring(QQuickWindow *window)
{
    auto *action = window->findChild<QObject *>(QStringLiteral("tracksAction"));
    QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
    auto *touch = QTest::createTouchDevice();
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    const auto tap = [window, touch](QQuickItem *control, bool entry = false) {
        if (!control || !control->isVisible())
            return false;
        const auto position = entry
            ? control->mapToScene(QPointF(40, control->height() / 2)).toPoint()
            : sceneCenter(control);
        if (!QRect(QPoint(), window->size()).contains(position))
            return false;
        QTest::touchEvent(window, touch).press(0, position, window);
        QTest::touchEvent(window, touch).release(0, position, window);
        return true;
    };
    QTRY_VERIFY(item("trackEntry") && item("trackEntry")->isVisible());
    waitForLayers(window);
    if (QTest::currentTestFailed())
        return;
    QVERIFY(!window->grabWindow().isNull());
    QVERIFY(tap(item("trackEntry"), true));
    QTRY_VERIFY(item("trackAppearance") && item("trackAppearance")->isVisible());
    waitForLayers(window);
    if (QTest::currentTestFailed())
        return;
    QVERIFY(!window->grabWindow().isNull());
    QVERIFY(tap(item("trackAppearance")));
    QTRY_VERIFY(item("trackColoring") && item("trackColoring")->isVisible());
    QVERIFY(!window->grabWindow().isNull());
    QVERIFY(tap(item("trackColoring")));
    QTRY_VERIFY(item("trackColoring-speed") && item("trackColoring-speed")->isVisible());
    QVERIFY(!window->grabWindow().isNull());
    QVERIFY(tap(item("trackColoring-speed")));
    QTRY_COMPARE(item("trackColoring")->property("currentValue").toString(), QStringLiteral("speed"));
    saveScreenshot(window, QStringLiteral("phone-track-color-by-speed.png"));
    QTRY_VERIFY(item("saveTrackAppearance") && item("saveTrackAppearance")->isVisible());
    QVERIFY(tap(item("saveTrackAppearance")));
}

void MapViewTest::colorsTracksBySpeedWithTouch()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    writeSpeedSample(directory);
    if (QTest::currentTestFailed())
        return;
    Tracks tracks(directory.path());
    const int row = tracks.rowForFile("speed.gpx");
    QVERIFY(row >= 0);
    QVERIFY(tracks.setShown(row, true));

    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("width"), 390}, {QStringLiteral("height"), 800},
                                           {QStringLiteral("tracks"), QVariant::fromValue(&tracks)}});
    QVERIFY(window);
    chooseSpeedColoring(window);
    if (QTest::currentTestFailed())
        return;
    QTRY_COMPARE(tracks.appearance(row).value("coloring").toString(), QStringLiteral("speed"));
    const auto segments = tracks.visibleSegments();
    QCOMPARE(segments.size(), 1);
    QCOMPARE(segments.first().colors.size(), segments.first().points.size());
}
