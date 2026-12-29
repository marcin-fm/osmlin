#include <OsmAndCore/QtExtensions.h>
#include <OsmAndCore.h>
#include <OsmAndCore/CoreResourcesEmbeddedBundle.h>
#include <OsmAndCore/Map/MapStylesCollection.h>
#include <OsmAndCore/Map/ResolvedMapStyle.h>
#include "routing/RouteProvider.h"
#include "routing/rendering/RouteLineStyle.h"
#include <QtTest>

class RouteLineStyleTest : public QObject
{
    Q_OBJECT
private slots:
    void initTestCase();
    void ordinaryRoute();
    void transit_data();
    void transit();
    void missingAttributes();

private:
    OsmAnd::MapStylesCollection m_styles;
    std::shared_ptr<const OsmAnd::ResolvedMapStyle> m_style;
    std::shared_ptr<const OsmAnd::ResolvedMapStyle> m_emptyStyle;
};

void RouteLineStyleTest::initTestCase()
{
    QVERIFY(m_styles.addStyleFromByteArray(R"(
      <renderingStyle name="lines" version="1">
        <renderingConstant name="default3DBuildingHeight" value="3.0"/>
        <renderingConstant name="default3DBuildingLevelHeight" value="3.0"/>
        <renderingAttribute name="route">
          <case nightMode="true" color="#112233" strokeWidth="9:8"/>
          <case nightMode="false" minzoom="15" color="#445566" strokeWidth="12:8"/>
          <case nightMode="false" maxzoom="14" color="#778899"/>
        </renderingAttribute>
        <renderingAttribute name="walkingRouteLine">
          <case color="#102030" strokeWidth="3"/>
        </renderingAttribute>
        <renderingAttribute name="straightWalkingRouteLine">
          <case color="#203040" strokeWidth="4"/>
        </renderingAttribute>
        <renderingAttribute name="publicTransportLine">
          <case tag="pt_line" value="special" nightMode="true" color="#334455" strokeWidth="13"/>
          <case tag="pt_line" value="special" minzoom="15" color="#556677" strokeWidth="11"/>
          <case tag="pt_line" value="special" color="#778899" strokeWidth="9"/>
          <case color="#123456" strokeWidth="6"/>
        </renderingAttribute>
        <renderingAttribute name="routeBusColor"><case attrColorValue="#010101"/></renderingAttribute>
        <renderingAttribute name="routeFerryColor"><case attrColorValue="#020202"/></renderingAttribute>
        <renderingAttribute name="routeFunicularColor"><case attrColorValue="#030303"/></renderingAttribute>
        <renderingAttribute name="routeLightrailColor"><case attrColorValue="#040404"/></renderingAttribute>
        <renderingAttribute name="routeTrainColor"><case attrColorValue="#050505"/></renderingAttribute>
        <renderingAttribute name="routeShareTaxiColor"><case attrColorValue="#060606"/></renderingAttribute>
        <renderingAttribute name="routeTramColor"><case attrColorValue="#070707"/></renderingAttribute>
        <renderingAttribute name="routeTrolleybusColor"><case attrColorValue="#080808"/></renderingAttribute>
        <renderingAttribute name="customColor"><case attrColorValue="#abcdef"/></renderingAttribute>
        <renderingAttribute name="noColor"><case attrStringValue="none"/></renderingAttribute>
      </renderingStyle>)", QStringLiteral("lines.render.xml")));
    QVERIFY(m_styles.addStyleFromByteArray(R"(
      <renderingStyle name="empty" version="1">
        <renderingConstant name="default3DBuildingHeight" value="3.0"/>
        <renderingConstant name="default3DBuildingLevelHeight" value="3.0"/>
      </renderingStyle>)", QStringLiteral("empty.render.xml")));
    m_style = m_styles.getResolvedStyleByName(QStringLiteral("lines"));
    m_emptyStyle = m_styles.getResolvedStyleByName(QStringLiteral("empty"));
    QVERIFY(m_style);
    QVERIFY(m_emptyStyle);
}

void RouteLineStyleTest::ordinaryRoute()
{
    QCOMPARE(RouteLineStyle::ordinary(m_style, false, 14, 1), qMakePair(0xff778899u, 12.f));
    QCOMPARE(RouteLineStyle::ordinary(m_style, false, 15, 1), qMakePair(0xff445566u, 20.f));
    QCOMPARE(RouteLineStyle::ordinary(m_style, false, 15, 2), qMakePair(0xff445566u, 16.f));
    QCOMPARE(RouteLineStyle::ordinary(m_style, true, 15, 1), qMakePair(0xff112233u, 17.f));
    QCOMPARE(RouteLineStyle::ordinary(m_emptyStyle, false, 15, 2), qMakePair(0xff2678e5u, 12.f));
}

void RouteLineStyleTest::transit_data()
{
    QTest::addColumn<QString>("type");
    QTest::addColumn<bool>("estimated");
    QTest::addColumn<QString>("overrideName");
    QTest::addColumn<bool>("night");
    QTest::addColumn<int>("zoom");
    QTest::addColumn<quint32>("color");
    QTest::addColumn<float>("width");
    const auto row = [](const char *name, const char *type, quint32 color) {
        QTest::newRow(name) << QString::fromLatin1(type) << false << QString() << false << 14 << color << 6.0f;
    };
    QTest::newRow("walking") << QString() << false << QString() << false << 14 << quint32(0xff102030) << 3.0f;
    QTest::newRow("estimated-walking") << QString() << true << QString() << false << 14 << quint32(0xff203040) << 4.0f;
    row("bus", "bus", 0xff010101);
    row("ferry", "ferry", 0xff020202);
    row("funicular", "funicular", 0xff030303);
    row("light-rail", "light_rail", 0xff040404);
    row("monorail", "monorail", 0xff040404);
    row("railway", "railway", 0xff050505);
    row("subway", "subway", 0xff050505);
    row("train", "train", 0xff050505);
    row("share-taxi", "share_taxi", 0xff060606);
    row("tram", "tram", 0xff070707);
    row("trolleybus", "trolleybus", 0xff080808);
    QTest::newRow("override") << QStringLiteral("bus") << false << QStringLiteral("customColor") << false << 14 << quint32(0xffabcdef) << 6.0f;
    QTest::newRow("missing-override") << QStringLiteral("bus") << false << QStringLiteral("absent") << false << 14 << quint32(0xff123456) << 6.0f;
    QTest::newRow("override-without-color") << QStringLiteral("bus") << false << QStringLiteral("noColor") << false << 14 << quint32(0xff123456) << 6.0f;
    QTest::newRow("unknown-ignores-override") << QStringLiteral("unknown") << false << QStringLiteral("customColor") << false << 14 << quint32(0xff123456) << 6.0f;
    QTest::newRow("tag-day-low") << QStringLiteral("special") << false << QString() << false << 14 << quint32(0xff778899) << 9.0f;
    QTest::newRow("tag-day-high") << QStringLiteral("special") << false << QString() << false << 15 << quint32(0xff556677) << 11.0f;
    QTest::newRow("tag-night") << QStringLiteral("special") << false << QString() << true << 15 << quint32(0xff334455) << 13.0f;
}

void RouteLineStyleTest::transit()
{
    QFETCH(QString, type);
    QFETCH(bool, estimated);
    QFETCH(QString, overrideName);
    QFETCH(bool, night);
    QFETCH(int, zoom);
    QFETCH(quint32, color);
    QFETCH(float, width);
    RouteProvider::TransitLeg leg;
    leg.type = type;
    leg.estimated = estimated;
    leg.colorAttribute = overrideName;
    const auto result = RouteLineStyle::transit(m_style, night, zoom, leg);
    QCOMPARE(result.first, color);
    QCOMPARE(result.second, width);
}

void RouteLineStyleTest::missingAttributes()
{
    RouteProvider::TransitLeg leg;
    auto result = RouteLineStyle::transit(m_emptyStyle, false, 14, leg);
    QCOMPARE(result.first, quint32(0xff407ef5));
    QCOMPARE(result.second, 8.0f);
    leg.estimated = true;
    result = RouteLineStyle::transit(m_emptyStyle, false, 14, leg);
    QCOMPARE(result.first, quint32(0xff407ef5));
    QCOMPARE(result.second, 8.0f);
    leg.type = QStringLiteral("bus");
    result = RouteLineStyle::transit(m_emptyStyle, false, 14, leg);
    QCOMPARE(result.first, quint32(0xcc2f7af5));
    QCOMPARE(result.second, 8.0f);
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    const auto resources = OsmAnd::CoreResourcesEmbeddedBundle::loadFromLibrary(
        QCoreApplication::applicationDirPath() + QStringLiteral(OSMLIN_RESOURCES_BUNDLE));
    if (!OsmAnd::InitializeCore(resources))
        return EXIT_FAILURE;
    RouteLineStyleTest test;
    const int result = QTest::qExec(&test, argc, argv);
    OsmAnd::ReleaseCore();
    return result;
}
#include "RouteLineStyleTest.moc"
