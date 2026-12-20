#include "search/CoordinateFormats.h"
#include "search/CoordinateQueryParser.h"

#include <QPointF>
#include <QTest>

#include <cmath>

class CoordinateQueryRulesTest : public QObject
{
    Q_OBJECT

private slots:
    void parsesCoordinateRules_data();
    void parsesCoordinateRules();
    void rejectsInvalidCoordinateRules_data();
    void rejectsInvalidCoordinateRules();
    void completesShortPlusCodeAgainstReference();
    void parsesGridCoordinate();
};

void CoordinateQueryRulesTest::parsesCoordinateRules_data()
{
    QTest::addColumn<QString>("query");
    QTest::addColumn<QPointF>("expected");
    QTest::newRow("decimal") << QStringLiteral("56.95,24.1") << QPointF(24.1, 56.95);
    QTest::newRow("labelled") << QStringLiteral("Latitude 12.34 Longitude -56.78")
                              << QPointF(-56.78, 12.34);
    QTest::newRow("hemisphere") << QStringLiteral("56° 57' N, 24° 6' E")
                                << QPointF(24.1, 56.95);
    QTest::newRow("geo-uri") << QStringLiteral("geo:56.95,24.1?z=17") << QPointF(24.1, 56.95);
    QTest::newRow("osm-link") << QStringLiteral("https://osm.org/?mlat=56.96&mlon=24.2")
                              << QPointF(24.2, 56.96);
    QTest::newRow("osmand-link") << QStringLiteral("https://osmand.net/map?lat=-90&lon=180")
                                 << QPointF(180, -90);
}

void CoordinateQueryRulesTest::parsesCoordinateRules()
{
    QFETCH(QString, query);
    QFETCH(QPointF, expected);

    const auto target = CoordinateQueryParser::parseWithCenter(query, QPointF(24.1, 56.95));
    QVERIFY(target.has_value());
    QVERIFY(std::abs(target->location.x() - expected.x()) < 0.000001);
    QVERIFY(std::abs(target->location.y() - expected.y()) < 0.000001);
}

void CoordinateQueryRulesTest::rejectsInvalidCoordinateRules_data()
{
    QTest::addColumn<QString>("query");
    QTest::newRow("latitude-out-of-range") << QStringLiteral("91,24.1");
    QTest::newRow("longitude-out-of-range") << QStringLiteral("56.95,181");
    QTest::newRow("incomplete-pair") << QStringLiteral("56.95");
    QTest::newRow("duplicate-link-marker") << QStringLiteral("https://osm.org/?mlat=56&mlat=57&mlon=24");
    QTest::newRow("route-link") << QStringLiteral("https://osm.org/?query=50,30&route=1,2;3,4");
}

void CoordinateQueryRulesTest::rejectsInvalidCoordinateRules()
{
    QFETCH(QString, query);
    QVERIFY(!CoordinateQueryParser::parseWithCenter(query, QPointF(24.1, 56.95)));
}

void CoordinateQueryRulesTest::completesShortPlusCodeAgainstReference()
{
    const auto target = CoordinateQueryParser::parseWithCenter(
        QStringLiteral("26+3M4"), QPointF(24.1617, 56.9251));
    QVERIFY(target.has_value());
    QVERIFY(std::abs(target->location.x() - 24.161703125) < 0.000001);
    QVERIFY(std::abs(target->location.y() - 56.9001375) < 0.000001);
}

void CoordinateQueryRulesTest::parsesGridCoordinate()
{
    const auto point = CoordinateFormats::parseGrid(QStringLiteral("849VCWC8+R9CFGHJ"));
    QVERIFY(point);
    QVERIFY(std::abs(point->x() - (-122.084)) < 0.001);
    QVERIFY(std::abs(point->y() - 37.422) < 0.001);
}

QTEST_APPLESS_MAIN(CoordinateQueryRulesTest)

#include "CoordinateQueryRulesTest.moc"
