#include <OsmAndCore/QtExtensions.h>
#include <OsmAndCore/Map/MapStylesCollection.h>
#include <OsmAndCore/Map/ResolvedMapStyle.h>

#include "MapViewTest.h"
#include "TrackRouteInfoTest.h"
#include "TrackRenderingWindow.h"
#include "fixtures/MapDownloadFixtures.h"
#include "map/MapStyles.h"
#include "tracks/Tracks.h"
#include "tracks/route-info/RouteInfoClassifier.h"

#include <memory>

#include <QDir>
#include <QFileInfo>
#include <QTemporaryDir>
#include <QtTest>

using namespace MapViewTestSupport;

namespace {

QByteArray importedRouteInfoGpx()
{
    return R"(<gpx version="1.1" creator="OsmAndRouterV2" xmlns="http://www.topografix.com/GPX/1/1" xmlns:osmand="https://osmand.net"><extensions><osmand:coloring_type>route_info_surface</osmand:coloring_type><osmand:width>bold</osmand:width></extensions><trk><trkseg>
      <trkpt lat="0" lon="-0.004"/><trkpt lat="0" lon="0"/><trkpt lat="0" lon="0.004"/>
      <extensions><osmand:route><osmand:segment startTrkptIdx="0" length="2" types="0,1,2,6,8"/>
      <osmand:segment startTrkptIdx="1" length="2" types="4,5,3,7,9"/></osmand:route>
      <osmand:types><osmand:type t="highway" v="residential"/><osmand:type t="smoothness" v="good"/>
      <osmand:type t="surface" v="gravel"/><osmand:type t="surface" v="asphalt"/><osmand:type t="highway" v="primary"/><osmand:type t="smoothness" v="bad"/><osmand:type t="tracktype" v="grade1"/><osmand:type t="tracktype" v="grade5"/><osmand:type t="winter_road" v="yes"/><osmand:type t="ice_road" v="yes"/></osmand:types>
      </extensions></trkseg></trk></gpx>)";
}

QByteArray importedLegacyRouteInfoGpx(QByteArray gpx)
{
    gpx.replace(" startTrkptIdx=\"0\"", "");
    gpx.replace(" startTrkptIdx=\"1\"", "");
    gpx.replace("</trk></gpx>", "</trk><rte><rtept lat=\"0\" lon=\"-0.004\"><extensions><osmand:trkpt_idx>0</osmand:trkpt_idx></extensions></rtept><rtept lat=\"0\" lon=\"0.004\"><extensions><osmand:trkpt_idx>2</osmand:trkpt_idx></extensions></rtept></rte></gpx>");
    return gpx;
}

}

void MapViewTest::rendersImportedRouteInfo()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QByteArray gpx = importedRouteInfoGpx();
    QVERIFY(QDir().mkpath(directory.filePath("tracks")));
    QVERIFY(MapDownloadFixtures::writeFile(directory.filePath("tracks/route.gpx"), gpx));
    Tracks tracks(directory.filePath("tracks"));
    const int row = tracks.rowForFile("route.gpx");
    QVERIFY(row >= 0);
    QVERIFY(tracks.setShown(row, true));
    const auto segments = tracks.visibleSegments();
    QCOMPARE(segments.size(), 1);
    QCOMPARE(segments.first().routeInfo.size(), 2);
    QCOMPARE(segments.first().routeInfoAttribute, QStringLiteral("routeInfo_surface"));
    const QByteArray missingStarts = importedLegacyRouteInfoGpx(gpx);
    QVERIFY(QDir().mkpath(directory.filePath("legacy")));
    QVERIFY(MapDownloadFixtures::writeFile(directory.filePath("legacy/legacy.gpx"), missingStarts));
    Tracks legacy(directory.filePath("legacy"));
    QVERIFY(legacy.setShown(legacy.rowForFile("legacy.gpx"), true));
    QCOMPARE(legacy.visibleSegments().size(), 1);
    QCOMPARE(legacy.visibleSegments().first().routeInfo.size(), 2);
    QCOMPARE(legacy.visibleSegments().first().routeInfo.last().firstEdge, 1);
    const auto style = MapStyles::bundled()->getResolvedStyleByName(QStringLiteral("default"));
    QVERIFY(style);
    const auto first = RouteInfoClassifier::classify(style, style, "routeInfo_surface", segments.first().routeInfo[0].tags, false);
    const auto second = RouteInfoClassifier::classify(style, style, "routeInfo_surface", segments.first().routeInfo[1].tags, false);
    QVERIFY(first && second);
    QVERIFY(first->color && second->color && first->color != second->color);
    QVERIFY(legacy.setBatchAppearance({"legacy.gpx"}, {{"coloring", "routeInfo_smoothness"}}));
    const auto legacyFirst = RouteInfoClassifier::classify(style, style, "routeInfo_smoothness", legacy.visibleSegments().first().routeInfo[0].tags, false);
    const auto legacySecond = RouteInfoClassifier::classify(style, style, "routeInfo_smoothness", legacy.visibleSegments().first().routeInfo[1].tags, false);
    QVERIFY(legacyFirst && legacySecond && legacyFirst->color && legacySecond->color);
    TrackRenderingWindow rendering;
    rendering.open(tracks, {0, 0});
    if (QTest::currentTestFailed())
        return;
    auto *window = rendering.window;
    auto *map = rendering.map;
    const auto showsBoth = [window](QRgb left, QRgb right) {
        const auto image = mapImage(window);
        return showsTrack(image, left) && showsTrack(image, right);
    };
    QTRY_VERIFY(showsBoth(first->color, second->color));
    saveScreenshot(window, QStringLiteral("track-route-info.png"));
    QVERIFY(tracks.setBatchAppearance({"route.gpx"}, {{"visualization", "fixed_height"},
        {"fixedHeight", 500.0}, {"linePosition", "bottom"}, {"wallColor", "altitude"}}));
    const QColor a = QColor::fromRgba(first->color), b = QColor::fromRgba(second->color);
    const auto midpoint = qRgb((a.red() + b.red()) / 2, (a.green() + b.green()) / 2,
                               (a.blue() + b.blue()) / 2);
    QTest::qWait(1500);
    saveScreenshot(window, QStringLiteral("track-route-wall-reproducer.png"));
    const auto bottomRoute = mapImage(window);
    QVERIFY(hasMapDetail(bottomRoute));
    QVERIFY(!showsTrack(bottomRoute, midpoint));
    map->restoreTilt(45, 45);
    QVERIFY(tracks.setBatchAppearance({"route.gpx"}, {{"linePosition", "top_bottom"}}));
    QTest::qWait(1500);
    const auto raisedRoute = mapImage(window);
    QVERIFY(hasMapDetail(raisedRoute));
    QVERIFY(tracks.setBatchAppearance({"route.gpx"}, {{"visualization", ""}}));
    QTest::qWait(1500);
    const auto flatRoute = changedMapImage(window, {raisedRoute});
    QVERIFY(hasMapDetail(flatRoute));
    QVERIFY(tracks.setBatchAppearance({"route.gpx"}, {{"visualization", "fixed_height"}}));
    QTest::qWait(1500);
    const auto restoredWall = changedMapImage(window, {flatRoute});
    QVERIFY(hasMapDetail(restoredWall));
    saveScreenshot(window, QStringLiteral("track-route-raised-wall.png"));
    QVERIFY(tracks.setBatchAppearance({"route.gpx"}, {{"wallColor", "upward_gradient"}}));
    QTest::qWait(1500);
    QVERIFY(hasMapDetail(changedMapImage(window, {raisedRoute, restoredWall})));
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
    QTRY_VERIFY(showsBoth(0xff1122dd, 0xffdd2211));
    saveScreenshot(window, QStringLiteral("track-route-custom-style.png"));
    QVERIFY(map->setMapAppearance(QStringLiteral("default"), 100, 100));
    QTRY_VERIFY(showsBoth(first->color, second->color));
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
    map->setTracks(&legacy);
    QTRY_VERIFY(showsBoth(legacyFirst->color, legacySecond->color));
    saveScreenshot(window, QStringLiteral("track-route-missing-start.png"));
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
    QTRY_VERIFY(showsBoth(first->color, second->color));
    saveScreenshot(window, QStringLiteral("track-route-extended-ends.png"));
    map->restoreMaps({QUrl::fromLocalFile(QStringLiteral(OSMLIN_TEST_MAP))}, {0, 0}, 16);
    map->setTracks(&tracks);
    QVERIFY(tracks.setBatchAppearance({"route.gpx"}, {{"coloring", "routeInfo_smoothness"}}));
    const auto smooth = RouteInfoClassifier::classify(style, style, "routeInfo_smoothness",
                                                        segments.first().routeInfo[0].tags, false);
    QVERIFY(smooth && smooth->color);
    const auto secondSmooth = RouteInfoClassifier::classify(style, style, "routeInfo_smoothness",
                                                              segments.first().routeInfo[1].tags, false);
    QVERIFY(secondSmooth && secondSmooth->color && secondSmooth->color != smooth->color);
    QTRY_VERIFY(showsBoth(smooth->color, secondSmooth->color));
    saveScreenshot(window, QStringLiteral("track-route-smoothness.png"));
    QByteArray unknown = gpx;
    unknown.replace("v=\"bad\"", "v=\"not_known\"");
    QVERIFY(QDir().mkpath(directory.filePath("unknown")));
    QVERIFY(MapDownloadFixtures::writeFile(directory.filePath("unknown/unknown.gpx"), unknown));
    Tracks unknownTracks(directory.filePath("unknown"));
    QVERIFY(unknownTracks.setBatchAppearance({"unknown.gpx"}, {{"coloring", "routeInfo_smoothness"}}));
    unknownTracks.setShown(unknownTracks.rowForFile("unknown.gpx"), true);
    map->setTracks(&unknownTracks);
    QTRY_VERIFY(showsBoth(smooth->color, 0xffc8c8c8));
    saveScreenshot(window, QStringLiteral("track-route-unknown-smoothness.png"));
    map->setTracks(&tracks);
    QVERIFY(tracks.setBatchAppearance({"route.gpx"}, {{"coloring", "routeInfo_roadClass"}}));
    const auto road = RouteInfoClassifier::classify(style, style, "routeInfo_roadClass",
                                                      segments.first().routeInfo[0].tags, false);
    QVERIFY(road && road->color);
    const auto secondRoad = RouteInfoClassifier::classify(style, style, "routeInfo_roadClass",
                                                            segments.first().routeInfo[1].tags, false);
    QVERIFY(secondRoad && secondRoad->color && secondRoad->color != road->color);
    QTRY_VERIFY(showsBoth(road->color, secondRoad->color));
    saveScreenshot(window, QStringLiteral("track-route-road-type.png"));
    QVERIFY(tracks.setBatchAppearance({"route.gpx"}, {{"coloring", "routeInfo_tracktype"}}));
    const auto firm = RouteInfoClassifier::classify(style, style, "routeInfo_tracktype",
                                                     segments.first().routeInfo[0].tags, false);
    const auto soft = RouteInfoClassifier::classify(style, style, "routeInfo_tracktype",
                                                     segments.first().routeInfo[1].tags, false);
    QVERIFY(firm && soft && firm->color && soft->color && firm->color != soft->color);
    QTRY_VERIFY(showsBoth(firm->color, soft->color));
    saveScreenshot(window, QStringLiteral("track-route-firmness.png"));
}

namespace {
struct RouteEdgeFixture
{
    QTemporaryDir directory;
    const QByteArray gpx = importedRouteInfoGpx();
    std::unique_ptr<Tracks> storage;
    QRgb left = 0;
    QRgb right = 0;
    TrackRenderingWindow rendering;

    void open();
};

void RouteEdgeFixture::open()
{
    QVERIFY(directory.isValid());
    QVERIFY(QDir().mkpath(directory.filePath("tracks")));
    QVERIFY(MapDownloadFixtures::writeFile(directory.filePath("tracks/route.gpx"), gpx));
    storage = std::make_unique<Tracks>(directory.filePath("tracks"));
    auto &tracks = *storage;
    const int row = tracks.rowForFile("route.gpx");
    QVERIFY(row >= 0);
    QVERIFY(tracks.setShown(row, true));
    const auto segments = tracks.visibleSegments();
    QCOMPARE(segments.size(), 1);
    QCOMPARE(segments.first().routeInfo.size(), 2);
    QCOMPARE(segments.first().routeInfoAttribute, QStringLiteral("routeInfo_surface"));
    const auto style = MapStyles::bundled()->getResolvedStyleByName(QStringLiteral("default"));
    QVERIFY(style);
    const auto first = RouteInfoClassifier::classify(style, style, "routeInfo_surface", segments.first().routeInfo[0].tags, false);
    const auto second = RouteInfoClassifier::classify(style, style, "routeInfo_surface", segments.first().routeInfo[1].tags, false);
    QVERIFY(first && second);
    QVERIFY(first->color && second->color && first->color != second->color);
    left = first->color;
    right = second->color;
    rendering.open(tracks, {0, 0});
    if (QTest::currentTestFailed())
        return;
}
}

void TrackRouteInfoTest::rendersCollapsedRouteEdges()
{
    RouteEdgeFixture fixture;
    fixture.open();
    if (QTest::currentTestFailed())
        return;
    const auto &directory = fixture.directory;
    const auto &gpx = fixture.gpx;
    auto &rendering = fixture.rendering;
    auto *window = rendering.window;
    auto *map = rendering.map;
    const auto showsBoth = [window](QRgb left, QRgb right) {
        const auto image = mapImage(window);
        return showsTrack(image, left) && showsTrack(image, right);
    };
    QByteArray duplicate = gpx;
    duplicate.replace("<trkpt lat=\"0\" lon=\"0\"/><trkpt lat=\"0\" lon=\"0.004\"/>",
                      "<trkpt lat=\"0\" lon=\"0\"/><trkpt lat=\"0\" lon=\"0\"/><trkpt lat=\"0\" lon=\"0.004\"/>");
    duplicate.replace("startTrkptIdx=\"1\" length=\"2\"", "startTrkptIdx=\"2\" length=\"2\"");
    QVERIFY(QDir().mkpath(directory.filePath("duplicates")));
    QVERIFY(MapDownloadFixtures::writeFile(directory.filePath("duplicates/duplicate.gpx"), duplicate));
    Tracks duplicates(directory.filePath("duplicates"));
    QVERIFY(duplicates.setShown(duplicates.rowForFile("duplicate.gpx"), true));
    QVERIFY(duplicates.setBatchAppearance({"duplicate.gpx"}, {{"coloring", ""}, {"color", "#d00d0d"}}));
    map->setTracks(&duplicates);
    QTRY_VERIFY(showsTrack(mapImage(window), 0xffd00d0d));
    QVERIFY(duplicates.setBatchAppearance({"duplicate.gpx"}, {{"coloring", "routeInfo_surface"}}));
    QTRY_VERIFY(showsBoth(fixture.left, fixture.right));
    saveScreenshot(window, QStringLiteral("track-route-duplicate-boundary.png"));
}

void TrackRouteInfoTest::rendersJoinedSegmentColors()
{
    RouteEdgeFixture fixture;
    fixture.open();
    if (QTest::currentTestFailed())
        return;
    const auto &directory = fixture.directory;
    auto &rendering = fixture.rendering;
    auto *window = rendering.window;
    auto *map = rendering.map;
    const auto showsBoth = [window](QRgb left, QRgb right) {
        const auto image = mapImage(window);
        return showsTrack(image, left) && showsTrack(image, right);
    };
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
    QTRY_VERIFY(showsBoth(fixture.left, fixture.right));
    saveScreenshot(window, QStringLiteral("track-route-joined.png"));
    Tracks joinedReopened(directory.filePath("joined"));
    QCOMPARE(joinedReopened.visibleSegments().size(), 1);
    QCOMPARE(joinedReopened.visibleSegments().first().routeInfo.size(), 2);
    QByteArray separated = joined;
    separated.replace("<trkseg><trkpt lat=\"0\" lon=\"0\"/><trkpt lat=\"0\" lon=\"0.004\"/>",
                      "<trkseg><trkpt lat=\"0\" lon=\"0.001\"/><trkpt lat=\"0\" lon=\"0.004\"/>");
    QVERIFY(QDir().mkpath(directory.filePath("joined-gap")));
    QVERIFY(MapDownloadFixtures::writeFile(directory.filePath("joined-gap/gap.gpx"), separated));
    Tracks joinedGap(directory.filePath("joined-gap"));
    const int gapRow = joinedGap.rowForFile("gap.gpx");
    QVERIFY(joinedGap.setJoinSegments(gapRow, true));
    QVERIFY(!joinedGap.visibleSegments().isEmpty());
    QVERIFY(joinedGap.visibleSegments().first().routeInfo.isEmpty());
}

void TrackRouteInfoTest::fallsBackForMissingRouteRange()
{
    RouteEdgeFixture fixture;
    fixture.open();
    if (QTest::currentTestFailed())
        return;
    const auto &directory = fixture.directory;
    const auto &gpx = fixture.gpx;
    auto &rendering = fixture.rendering;
    auto *window = rendering.window;
    auto *map = rendering.map;
    map->restoreMaps({QUrl::fromLocalFile(QStringLiteral(OSMLIN_TEST_MAP))}, {0, 0}, 15);
    QByteArray gap = gpx;
    gap.replace("<trkpt lat=\"0\" lon=\"0\"/><trkpt lat=\"0\" lon=\"0.004\"/>",
                "<trkpt lat=\"0\" lon=\"-0.001\"/><trkpt lat=\"0\" lon=\"0.001\"/><trkpt lat=\"0\" lon=\"0.004\"/>");
    gap.replace("startTrkptIdx=\"1\" length=\"2\" types=\"4", "startTrkptIdx=\"2\" length=\"2\" types=\"4");
    QVERIFY(QDir().mkpath(directory.filePath("gap")));
    QVERIFY(MapDownloadFixtures::writeFile(directory.filePath("gap/gap.gpx"), gap));
    Tracks gapTracks(directory.filePath("gap"));
    QVERIFY(gapTracks.setShown(gapTracks.rowForFile("gap.gpx"), true));
    QVERIFY(gapTracks.setBatchAppearance({"gap.gpx"}, {{"color", "#d00d0d"}}));
    map->setTracks(&gapTracks);
    const auto showsGapFallback = [&] {
        const auto image = mapImage(window);
        return showsTrack(image, 0xffd00d0d) && !showsTrack(image, fixture.left)
            && !showsTrack(image, fixture.right);
    };
    QTRY_VERIFY(showsGapFallback());
    saveScreenshot(window, QStringLiteral("track-route-internal-gap.png"));
}

void TrackRouteInfoTest::distinguishesWinterAndIceEdges()
{
    RouteEdgeFixture fixture;
    fixture.open();
    if (QTest::currentTestFailed())
        return;
    auto &tracks = *fixture.storage;
    const auto segments = tracks.visibleSegments();
    const auto style = MapStyles::bundled()->getResolvedStyleByName(QStringLiteral("default"));
    QVERIFY(style);
    auto *window = fixture.rendering.window;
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


void MapViewTest::importedRouteInfoMetadata_data()
{
    QTest::addColumn<QString>("relativeFilePath");
    QTest::addColumn<QByteArray>("fixture");
    QTest::addColumn<int>("expectedRangeCount");

    QByteArray malformedTypes = importedRouteInfoGpx();
    malformedTypes.replace("types=\"4,5,3,7,9\"", "types=\"4,5,999,7,9\"");
    QTest::newRow("malformed-types") << QStringLiteral("bad/bad.gpx") << malformedTypes << 0;

    QByteArray multiTrackLegacy = importedLegacyRouteInfoGpx(importedRouteInfoGpx());
    multiTrackLegacy.replace("<trk><trkseg>", "<trk><trkseg></trkseg><trkseg><trkpt lat=\"0\" lon=\"-0.01\"/></trkseg></trk><trk><trkseg>");
    multiTrackLegacy.replace("<rte><rtept", "<rte><rtept lat=\"0\" lon=\"-0.01\"><extensions><osmand:trkpt_idx>0</osmand:trkpt_idx></extensions></rtept></rte><rte><rtept");
    QTest::newRow("multi-track-legacy-indices") << QStringLiteral("multi/multi.gpx") << multiTrackLegacy << 2;

    QByteArray explicitBadIndex = importedRouteInfoGpx();
    explicitBadIndex.replace("</trk></gpx>", "</trk><rte><rtept lat=\"0\" lon=\"0\"><extensions><osmand:trkpt_idx>bad</osmand:trkpt_idx></extensions></rtept></rte></gpx>");
    QTest::newRow("explicit-bad-index") << QStringLiteral("explicit-bad/explicit.gpx") << explicitBadIndex << 2;
}

void MapViewTest::importedRouteInfoMetadata()
{
    QFETCH(QString, relativeFilePath);
    QFETCH(QByteArray, fixture);
    QFETCH(int, expectedRangeCount);

    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QFileInfo fileInfo(directory.filePath(relativeFilePath));
    QVERIFY(QDir().mkpath(fileInfo.absolutePath()));
    QVERIFY(MapDownloadFixtures::writeFile(fileInfo.absoluteFilePath(), fixture));

    Tracks tracks(fileInfo.absolutePath());
    const int row = tracks.rowForFile(fileInfo.fileName());
    QVERIFY(row >= 0);
    QVERIFY(tracks.setShown(row, true));
    const auto segments = tracks.visibleSegments();
    QCOMPARE(segments.size(), 1);
    QCOMPARE(segments.first().routeInfo.size(), expectedRangeCount);
}
