#include "desktop/GeoLink.h"

#include <QtTest>

class GeoLinkTest : public QObject {
    Q_OBJECT

private slots:
    void parsesGeoLinks();
    void parsesAndroidGeoIntentRoundTrips();
    void rejectsMalformedOrInvalidCoordinates();
    void producesTargets();
};

void GeoLinkTest::parsesGeoLinks()
{
    const auto direct = GeoLink::parse(QStringLiteral("geo:56.92607,24.159547?z=12"));
    QVERIFY(direct);
    QCOMPARE(direct->position, QGeoCoordinate(56.92607, 24.159547));
    QCOMPARE(direct->zoom, 12);
    QVERIFY(direct->label.isEmpty() && direct->query.isEmpty());

    const auto named = GeoLink::parse(QStringLiteral("GEO:0,0?q=56.92607%2C24.159547%28River+walk%29"));
    QVERIFY(named);
    QCOMPARE(named->position, direct->position);
    QCOMPARE(named->label, QStringLiteral("River walk"));
    QVERIFY(named->query.isEmpty());

    const auto namedWithPunctuation = GeoLink::parse(
        QStringLiteral("geo:56.92607,24.159547?z=12&q=56.92607%2C24.159547%28River%20%28east%29%20%2B%20park%29"));
    QVERIFY(namedWithPunctuation);
    QCOMPARE(namedWithPunctuation->label, QStringLiteral("River (east) + park"));
    QCOMPARE(namedWithPunctuation->position, direct->position);
    QCOMPARE(namedWithPunctuation->zoom, 12);

    const auto address = GeoLink::parse(QStringLiteral("geo:0,0?q=12+A%2BB%20Street%2C+Riga"));
    QVERIFY(address);
    QCOMPARE(address->query, QStringLiteral("12 A+B Street, Riga"));
    QVERIFY(!GeoLink::parse(QStringLiteral("geo:95,200")));
    QVERIFY(!GeoLink::parse(QStringLiteral("geo:55,z")));
    QVERIFY(!GeoLink::parse(QStringLiteral("https://example.net")));
}

void GeoLinkTest::parsesAndroidGeoIntentRoundTrips()
{
    const auto direct = GeoLink::parse(QStringLiteral("geo:34.99393,-106.61568"));
    QVERIFY(direct);
    QCOMPARE(direct->position.latitude(), 34.99393);
    QCOMPARE(direct->position.longitude(), -106.61568);
    QVERIFY(direct->label.isEmpty());
    QCOMPARE(direct->zoom, 0);

    // Android Maps commonly appends the place label to a coordinate.
    const auto labeled = GeoLink::parse(
        QStringLiteral("geo:34.99393,-106.61568?z=11 (Treasure Island)"));
    QVERIFY(labeled);
    QCOMPARE(labeled->label, QStringLiteral("Treasure Island"));
    QCOMPARE(labeled->zoom, 11);

    // GeoIntent's q parameter can carry a coordinate and label at 0,0.
    const auto searched = GeoLink::parse(
        QStringLiteral("geo:0,0?z=15&q=50.451300%2C30.569900%20(Kiev)"));
    QVERIFY(searched);
    QCOMPARE(searched->position.latitude(), 50.4513);
    QCOMPARE(searched->position.longitude(), 30.5699);
    QCOMPARE(searched->label, QStringLiteral("Kiev"));
    QCOMPARE(searched->zoom, 15);

    // A non-coordinate search is preserved for the caller to resolve.
    const auto address = GeoLink::parse(
        QStringLiteral("geo:0,0?q=1600+Amphitheatre+Parkway%2C+CA"));
    QVERIFY(address);
    QCOMPARE(address->position.latitude(), 0.0);
    QCOMPARE(address->position.longitude(), 0.0);
    QCOMPARE(address->query, QStringLiteral("1600 Amphitheatre Parkway, CA"));

    // Android/GeoPointParserUtil accepts the percent-encoded plus in a Plus Code.
    const auto plusCode = GeoLink::parse(QStringLiteral("geo:0,0?q=86HJV99P%2B29"));
    QVERIFY(plusCode);
    QCOMPARE(plusCode->query, QStringLiteral("86HJV99P+29"));
}

void GeoLinkTest::rejectsMalformedOrInvalidCoordinates()
{
    const QStringList invalid{
        QString(),
        QStringLiteral("https://example.com/?q=1,2"),
        QStringLiteral("geo:"),
        QStringLiteral("geo:?q=Paris"),
        QStringLiteral("geo:91,0"),
        QStringLiteral("geo:0,181"),
        QStringLiteral("geo:nan,1"),
        QStringLiteral("geo:1"),
        QStringLiteral("geo:1,2#fragment"),
        QStringLiteral("geo:1,2;u=NaN")
    };
    for (const auto &uri : invalid) {
        QVERIFY2(!GeoLink::parse(uri), qPrintable(uri));
    }

    // Invalid zoom values are ignored rather than invalidating a good point.
    const auto badZoom = GeoLink::parse(QStringLiteral("geo:1,2?z=99"));
    QVERIFY(badZoom);
    QCOMPARE(badZoom->position.latitude(), 1.0);
    QCOMPARE(badZoom->position.longitude(), 2.0);
    QCOMPARE(badZoom->zoom, 0);

    for (const auto &value : {QStringLiteral("0"), QStringLiteral("0.5"), QStringLiteral("1")}) {
        const auto link = GeoLink::parse(QStringLiteral("geo:1,2?z=") + value);
        QVERIFY(link);
        QCOMPARE(link->zoom, 1);
    }
    for (const auto &value : {QStringLiteral("-1"), QStringLiteral("32"), QStringLiteral("nan")}) {
        const auto link = GeoLink::parse(QStringLiteral("geo:1,2?z=") + value);
        QVERIFY(link);
        QCOMPARE(link->zoom, 0);
    }
}

void GeoLinkTest::producesTargets()
{
    const auto point = GeoLink::parse(QStringLiteral("geo:56.92607,24.159547?z=12&m=River+walk"));
    QVERIFY(point);
    const QVariantMap expectedPoint{
        {QStringLiteral("location"), QPointF(24.159547, 56.92607)},
        {QStringLiteral("label"), QStringLiteral("River walk")},
        {QStringLiteral("query"), QString()},
        {QStringLiteral("zoom"), 12}
    };
    QCOMPARE(point->toTarget(), expectedPoint);

    const auto address = GeoLink::parse(QStringLiteral("geo:0,0?q=12+A%2BB%20Street%2C+Riga"));
    QVERIFY(address);
    const QVariantMap expectedAddress{
        {QStringLiteral("location"), QPointF(0, 0)},
        {QStringLiteral("label"), QString()},
        {QStringLiteral("query"), QStringLiteral("12 A+B Street, Riga")},
        {QStringLiteral("zoom"), 0}
    };
    QCOMPARE(address->toTarget(), expectedAddress);
}

QTEST_APPLESS_MAIN(GeoLinkTest)
#include "GeoLinkTest.moc"
