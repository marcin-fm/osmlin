#include <OsmAndCore/QtExtensions.h>
#include <OsmAndCore.h>
#include <OsmAndCore/CoreResourcesEmbeddedBundle.h>
#include <OsmAndCore/Map/MapStylesCollection.h>
#include <OsmAndCore/Map/ResolvedMapStyle.h>
#include "tracks/route-info/RouteInfoClassifier.h"
#include "tracks/route-info/RouteInfoRangeLookup.h"
#include "tracks/route-info/RouteInfoSegments.h"
#include <QBuffer>
#include <QtTest>

struct RouteColorCase {
    QList<RouteInfoRange> ranges{{0, 2, {{"surface", "gravel"}}}, {2, 3, {{"surface", "asphalt"}}}};
    QList<int> indices{0, 1, 2, 3};
    QList<int> firstIndices{0, 1, 2, 3};
    qsizetype pointCount = 4;
    QString attribute = QStringLiteral("routeInfo_surface");
};
Q_DECLARE_METATYPE(RouteColorCase)

class RouteInfoClassifierTest : public QObject
{
    Q_OBJECT
private slots:
    void realSurfaceAndFallback();
    void appliesCustomSurfaceRules();
    void decodesRouteSegments();
    void findsContainingRange();
    void extractsRoutePointIndexes();
    void copiesCoveredRanges();
    void colorsCompleteRoute_data();
    void colorsCompleteRoute();
};

void RouteInfoClassifierTest::colorsCompleteRoute_data()
{
    QTest::addColumn<RouteColorCase>("input");
    QTest::addColumn<QList<quint32>>("expected");
    const RouteColorCase defaults;
    QTest::newRow("consecutive-edges-share-first-range") << defaults
        << QList<quint32>{0xff112233, 0xff112233, 0xff445566, 0xff445566};

    auto uncolored = defaults;
    uncolored.ranges[1].tags = {{"surface", "unknown"}};
    QTest::newRow("uncolored-classification-is-grey") << uncolored
        << QList<quint32>{0xff112233, 0xff112233, 0xffc8c8c8, 0xffc8c8c8};
    const QList<quint32> noMapping;
    auto gap = defaults;
    gap.ranges = {{0, 1, {{"surface", "gravel"}}}, {2, 3, {{"surface", "asphalt"}}}};
    QTest::newRow("internal-gap-rejects-whole-list") << gap << noMapping;
    auto absentClassification = defaults;
    absentClassification.attribute = QStringLiteral("routeInfo_missing");
    QTest::newRow("absent-classification-rejects-whole-list") << absentClassification << noMapping;
    auto mismatchedIndices = defaults;
    mismatchedIndices.indices.removeLast();
    QTest::newRow("mismatched-indices") << mismatchedIndices << noMapping;
    auto mismatchedFirstIndices = defaults;
    mismatchedFirstIndices.firstIndices.removeLast();
    QTest::newRow("mismatched-first-indices") << mismatchedFirstIndices << noMapping;
    auto noPoints = defaults;
    noPoints.indices.clear();
    noPoints.firstIndices.clear();
    noPoints.pointCount = 0;
    QTest::newRow("no-points") << noPoints << noMapping;
    auto onePoint = defaults;
    onePoint.indices = {0};
    onePoint.firstIndices = {0};
    onePoint.pointCount = 1;
    QTest::newRow("one-point") << onePoint << noMapping;
    auto emptyAttribute = defaults;
    emptyAttribute.attribute.clear();
    QTest::newRow("empty-attribute") << emptyAttribute << noMapping;
    auto emptyRanges = defaults;
    emptyRanges.ranges.clear();
    QTest::newRow("empty-ranges") << emptyRanges << noMapping;
    auto extendedFirstIndex = defaults;
    extendedFirstIndex.firstIndices[1] = 3;
    QTest::newRow("first-index-controls-edge-end") << extendedFirstIndex << noMapping;
}

void RouteInfoClassifierTest::colorsCompleteRoute()
{
    QFETCH(RouteColorCase, input);
    QFETCH(QList<quint32>, expected);
    OsmAnd::MapStylesCollection styles;
    QVERIFY(styles.addStyleFromByteArray(R"(
      <renderingStyle name="colors" version="1">
        <renderingConstant name="default3DBuildingHeight" value="3.0"/>
        <renderingConstant name="default3DBuildingLevelHeight" value="3.0"/>
        <renderingAttribute name="routeInfo_surface">
          <case additional="surface=gravel" attrColorValue="#112233" attrStringValue="gravel"/>
          <case additional="surface=asphalt" attrColorValue="#445566" attrStringValue="asphalt"/>
          <case additional="surface=unknown" attrStringValue="unknown"/>
        </renderingAttribute>
      </renderingStyle>)", QStringLiteral("colors.render.xml")));
    const std::shared_ptr<const OsmAnd::IMapStyle> style = styles.getResolvedStyleByName(QStringLiteral("colors"));
    QVERIFY(style);
    const QHash<QString, QString> settings;
    const auto colors = RouteInfoClassifier::colorsForPoints(
        {input.ranges, input.indices, input.firstIndices, input.pointCount, input.attribute, style, style, false, settings});
    QCOMPARE(colors.has_value(), !expected.isEmpty());
    if (colors)
        QCOMPARE(*colors, expected);
}

void RouteInfoClassifierTest::extractsRoutePointIndexes()
{
    QByteArray data = R"(<gpx version="1.1" creator="test" xmlns="http://www.topografix.com/GPX/1/1" xmlns:osmand="https://osmand.net"><rte>
      <rtept lat="0" lon="0"><extensions><osmand:trkpt_idx>0</osmand:trkpt_idx></extensions></rtept>
      <rtept lat="0" lon="1"><extensions><osmand:trkpt_idx>bad</osmand:trkpt_idx></extensions></rtept>
      <rtept lat="0" lon="2"/><rtept lat="0" lon="3"><extensions><osmand:trkpt_idx>3</osmand:trkpt_idx></extensions></rtept>
      </rte></gpx>)";
    QBuffer buffer(&data);
    QVERIFY(buffer.open(QIODevice::ReadOnly));
    const auto doc = OsmAnd::GpxDocument::loadFrom(buffer);
    QVERIFY(doc);
    QCOMPARE(doc->routes.size(), 1);
    QVERIFY(doc->routes.first());
    QCOMPARE(RouteInfoSegments::routePointIndexes(doc->routes.first()->points), (QList<int>{0, -1, -1, 3}));
}

void RouteInfoClassifierTest::copiesCoveredRanges()
{
    const std::optional<QList<RouteInfoRange>> ranges = QList<RouteInfoRange>{
        {0, 2, {{"surface", "gravel"}}}, {3, 5, {{"surface", "asphalt"}}}};
    QList<RouteInfoRange> output{{9, 10, {}}};
    QVERIFY(RouteInfoSegments::appendCovered(output, ranges, 6, 12));
    QCOMPARE(output.size(), 3);
    QCOMPARE(output[1].firstEdge, 12);
    QCOMPARE(output[1].endEdge, 14);
    QCOMPARE(output[2].firstEdge, 15);
    QCOMPARE(output[2].endEdge, 17);
    QCOMPARE(output[2].tags.first().second, QStringLiteral("asphalt"));
    QCOMPARE(ranges->first().firstEdge, 0);
    QCOMPARE(ranges->last().endEdge, 5);
    QCOMPARE(ranges->first().tags.first().second, QStringLiteral("gravel"));
    QVERIFY(!RouteInfoSegments::appendCovered(output, ranges, 7, 0));
    QVERIFY(!RouteInfoSegments::appendCovered(output, QList<RouteInfoRange>{{1, 5, {}}}, 6, 0));
    QVERIFY(!RouteInfoSegments::appendCovered(output, std::nullopt, 6, 0));
    QVERIFY(!RouteInfoSegments::appendCovered(output, QList<RouteInfoRange>{}, 6, 0));
    QCOMPARE(output.size(), 3);
}

void RouteInfoClassifierTest::findsContainingRange()
{
    const QList<RouteInfoRange> ranges{{2, 4, {}}, {6, 9, {}}};
    QVERIFY(!findRouteInfoRange({}, 0, 1));
    QCOMPARE(findRouteInfoRange(ranges, 2, 4), &ranges[0]);
    QCOMPARE(findRouteInfoRange(ranges, 6, 9), &ranges[1]);
    QCOMPARE(findRouteInfoRange(ranges, 0, 2), &ranges[0]);
    QCOMPARE(findRouteInfoRange(ranges, 9, 12), &ranges[1]);
    QVERIFY(!findRouteInfoRange(ranges, 4, 6));
    QVERIFY(!findRouteInfoRange(ranges, 3, 7));
    QVERIFY(!findRouteInfoRange(ranges, 1, 3));
    QVERIFY(!findRouteInfoRange(ranges, 8, 10));

    const QList<RouteInfoRange> overlap{{2, 6, {}}, {4, 8, {}}};
    QCOMPARE(findRouteInfoRange(overlap, 4, 6), &overlap[0]);
    const QList<RouteInfoRange> reversed{{4, 8, {}}, {2, 6, {}}};
    QCOMPARE(findRouteInfoRange(reversed, 4, 6), &reversed[0]);
    const QList<RouteInfoRange> touching{{2, 4, {}}, {4, 6, {}}};
    QCOMPARE(findRouteInfoRange(touching, 4, 4), &touching[0]);
}

void RouteInfoClassifierTest::realSurfaceAndFallback()
{
    OsmAnd::MapStylesCollection styles;
    QVERIFY(styles.addStyleFromFile(QStringLiteral(OSMLIN_TEST_DEFAULT_STYLE)));
    const auto base = styles.getResolvedStyleByName(QStringLiteral("default"));
    QVERIFY(base);
    const RouteInfoClassifier::Tags tags{{"highway", "path"}, {"smoothness", "good"}, {"surface", "gravel"}};
    const auto real = RouteInfoClassifier::classify({}, base, "routeInfo_surface", tags, false);
    QVERIFY(real);
    QVERIFY(real->usedFallback);
    QCOMPARE(real->name, QStringLiteral("surface_gravel"));
    QVERIFY(real->color != 0u);
    const auto single = RouteInfoClassifier::classify({}, base, "routeInfo_surface",
                                                       {{"surface", "gravel"}}, false);
    QVERIFY(single);
    QCOMPARE(real->color, single->color);
    // Android's null-object additional matcher uses substring containment,
    // including suffixes of a different tag, rather than token boundaries.
    const auto suffix = RouteInfoClassifier::classify({}, base, "routeInfo_surface",
                                                       {{"nonsurface", "gravel"}}, false);
    QVERIFY(suffix);
    QCOMPARE(suffix->name, QStringLiteral("surface_gravel"));
    const auto road = RouteInfoClassifier::classify({}, base, "routeInfo_roadClass", tags, false);
    QVERIFY(road);
    QCOMPARE(road->name, QStringLiteral("highway_class_path"));
    const auto unknown = RouteInfoClassifier::classify({}, base, "routeInfo_surface",
                                                        {{"highway", "path"}, {"surface", "unknown"}}, false);
    QVERIFY(unknown);
    QCOMPARE(unknown->name, QStringLiteral("undefined"));
}

void RouteInfoClassifierTest::appliesCustomSurfaceRules()
{
    OsmAnd::MapStylesCollection styles;
    QVERIFY(styles.addStyleFromFile(QStringLiteral(OSMLIN_TEST_DEFAULT_STYLE)));
    QVERIFY(styles.addStyleFromByteArray(R"(
      <renderingStyle name="custom" version="1">
        <renderingConstant name="default3DBuildingHeight" value="3.0"/>
        <renderingConstant name="default3DBuildingLevelHeight" value="3.0"/>
        <renderingProperty attr="specialRoad" type="boolean" category="details"/>
        <renderingAttribute name="routeInfo_surface">
          <case additional="surface=gravel" specialRoad="true" attrColorValue="#abcdef" attrStringValue="custom_special"/>
          <case additional="surface=gravel" nightMode="true" attrColorValue="#112233" attrStringValue="custom_night"/>
          <case additional="surface=gravel" nightMode="false" attrColorValue="#445566" attrStringValue="custom_day"/>
        </renderingAttribute>
      </renderingStyle>)", QStringLiteral("custom.render.xml")));
    const auto base = styles.getResolvedStyleByName(QStringLiteral("default"));
    const auto custom = styles.getResolvedStyleByName(QStringLiteral("custom"));
    QVERIFY(base);
    QVERIFY(custom);
    const RouteInfoClassifier::Tags tags{{"highway", "path"}, {"smoothness", "good"}, {"surface", "gravel"}};
    const auto day = RouteInfoClassifier::classify(custom, base, "routeInfo_surface", tags, false);
    const auto night = RouteInfoClassifier::classify(custom, base, "routeInfo_surface", tags, true);
    QVERIFY(day);
    QVERIFY(night);
    QVERIFY(!day->usedFallback);
    QCOMPARE(day->name, QStringLiteral("custom_day"));
    QCOMPARE(night->name, QStringLiteral("custom_night"));
    QVERIFY(day->color != night->color);
    const auto special = RouteInfoClassifier::classify(custom, base, "routeInfo_surface", tags, false,
                                                        {{"specialRoad", "true"}});
    QVERIFY(special);
    QCOMPARE(special->name, QStringLiteral("custom_special"));
    const auto fallback = RouteInfoClassifier::classify(custom, base, "routeInfo_smoothness", tags, false);
    QVERIFY(fallback);
    QVERIFY(fallback->usedFallback);
    QCOMPARE(fallback->name, QStringLiteral("smoothness_good"));
    const auto directSmoothness = RouteInfoClassifier::classify({}, base, "routeInfo_smoothness", tags, false);
    QVERIFY(directSmoothness);
    QCOMPARE(fallback->color, directSmoothness->color);
    const auto unmatchedCustom = RouteInfoClassifier::classify(custom, base, "routeInfo_surface",
                                                                {{"surface", "asphalt"}}, false);
    QVERIFY(unmatchedCustom);
    QVERIFY(!unmatchedCustom->usedFallback);
    QCOMPARE(unmatchedCustom->name, QStringLiteral("undefined"));
    QVERIFY(!RouteInfoClassifier::classify(custom, base, "routeInfo_not_real", tags, false));
}

void RouteInfoClassifierTest::decodesRouteSegments()
{
    QByteArray data = R"(<gpx version="1.1" creator="OsmAndRouterV2" xmlns="http://www.topografix.com/GPX/1/1" xmlns:osmand="https://osmand.net"><trk><trkseg>
      <trkpt lat="0" lon="0"/><trkpt lat="0" lon="0.01"/><trkpt lat="0" lon="0.02"/><trkpt lat="0" lon="0.03"/>
      <extensions><osmand:route><osmand:segment startTrkptIdx="0" length="3" types="0,1,2"/>
      <osmand:segment startTrkptIdx="2" length="2" types="0,3"/></osmand:route>
      <osmand:types><osmand:type t="highway" v="path"/><osmand:type t="smoothness" v="good"/>
      <osmand:type t="surface" v="gravel"/><osmand:type t="surface" v="asphalt"/></osmand:types>
      </extensions></trkseg></trk></gpx>)";
    QBuffer buffer(&data);
    QVERIFY(buffer.open(QIODevice::ReadOnly));
    const auto doc = OsmAnd::GpxDocument::loadFrom(buffer);
    QVERIFY(doc);
    auto segment = doc->tracks.first()->segments.first();
    const auto ranges = RouteInfoSegments::decode(*segment);
    QVERIFY(ranges);
    QCOMPARE(ranges->size(), 2);
    QCOMPARE(ranges->at(0).firstEdge, 0);
    QCOMPARE(ranges->at(0).endEdge, 2);
    QCOMPARE(ranges->at(1).firstEdge, 2);
    QCOMPARE(ranges->at(1).endEdge, 3);
    QCOMPARE(ranges->at(0).tags.at(2).second, QStringLiteral("gravel"));
    QVERIFY(RouteInfoSegments::decode(*segment, {-1, 999}));
    segment->routeSegments[0]->startTrackPointIndex.clear();
    segment->routeSegments[1]->startTrackPointIndex.clear();
    QVERIFY(!RouteInfoSegments::decode(*segment));
    const auto inferred = RouteInfoSegments::decode(*segment, {0, 3});
    QVERIFY(inferred);
    QCOMPARE(inferred->at(0).firstEdge, 0);
    QCOMPARE(inferred->at(1).firstEdge, 2);
    QVERIFY(!RouteInfoSegments::decode(*segment, {0, 2}));
    segment->points.append(segment->points.last());
    const auto separated = RouteInfoSegments::decode(*segment, {0, 3, 4});
    QVERIFY(separated);
    QCOMPARE(separated->at(0).endEdge, 2);
    QCOMPARE(separated->at(1).firstEdge, 3);
    segment->points.removeLast();
    segment->routeSegments[0]->startTrackPointIndex = QStringLiteral("0");
    segment->routeSegments[1]->startTrackPointIndex = QStringLiteral("2");
    segment->routeSegments[1]->length = QStringLiteral("-2");
    const auto reversed = RouteInfoSegments::decode(*segment);
    QVERIFY(reversed);
    QCOMPARE(reversed->at(1).firstEdge, 2);
    QCOMPARE(reversed->at(1).endEdge, 3);
    segment->routeSegments[1]->length = QStringLiteral("2");
    segment->routeSegments[1]->types = QStringLiteral("0,999");
    QVERIFY(!RouteInfoSegments::decode(*segment));
    segment->routeSegments[1]->types = QStringLiteral("0,3");
    segment->routeSegments[1]->startTrackPointIndex = QStringLiteral("1");
    QVERIFY(!RouteInfoSegments::decode(*segment));
    segment->routeSegments[1]->startTrackPointIndex = QStringLiteral("2");
    segment->routeSegments[1]->length = QStringLiteral("5000000000");
    QVERIFY(!RouteInfoSegments::decode(*segment));
    segment->routeSegments[1]->length = QStringLiteral("-9223372036854775808");
    QVERIFY(!RouteInfoSegments::decode(*segment));
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    const auto resources = OsmAnd::CoreResourcesEmbeddedBundle::loadFromLibrary(
        QCoreApplication::applicationDirPath() + QStringLiteral(OSMLIN_RESOURCES_BUNDLE));
    if (!OsmAnd::InitializeCore(resources))
        return EXIT_FAILURE;
    RouteInfoClassifierTest test;
    const int result = QTest::qExec(&test, argc, argv);
    OsmAnd::ReleaseCore();
    return result;
}
#include "RouteInfoClassifierTest.moc"
