#include "search/MapSearch.h"
#include "search/CoordinateFormats.h"
#include "desktop/GeoLink.h"

#include <QLineF>
#include <QSignalSpy>
#include <QPointF>
#include <QUrl>
#include <QTest>

#include <algorithm>
#include <limits>

class CoordinateSearchTest : public QObject
{
    Q_OBJECT

private slots:
    void incompleteLatitude_data();
    void incompleteLatitude();
    void searchesCoordinates_data();
    void searchesCoordinates();
    void shortlinkZoom_data();
    void shortlinkZoom();
    void directTargetZoom_data();
    void directTargetZoom();
    void resultZoom();
    void acceptsExcessPlusCodePrecision();
    void resolvesNearbyShortPlusCodeAgainstMapCenter();
    void parsesNavigationLinks();
    void searchRankingStrictOrder();
    void completesEmptyQuickActionAddressWithoutCollection_data();
    void completesEmptyQuickActionAddressWithoutCollection();
};

void CoordinateSearchTest::incompleteLatitude_data()
{
    QTest::addColumn<QString>("input");
    QTest::addColumn<QString>("expected");
    QTest::newRow("overflow") << QStringLiteral("9").repeated(400) << QString();
    QTest::newRow("south-pole") << QStringLiteral("S 90") << QStringLiteral("-90");
    QTest::newRow("past-pole") << QStringLiteral("S 90.01") << QString();
    QTest::newRow("signed-hemisphere") << QStringLiteral("S-12.5") << QString();
    QTest::newRow("south") << QStringLiteral("S 12.5") << QStringLiteral("-12.5");
}

void CoordinateSearchTest::incompleteLatitude()
{
    QFETCH(QString, input);
    QFETCH(QString, expected);
    MapSearch search;
    QCOMPARE(search.incompleteLatitude(input), expected);
}

static void coordinateNotationRows()
{
    QTest::newRow("origin") << QStringLiteral("0, 0") << QPointF(0, 0) << true;
    QTest::newRow("decimal") << QStringLiteral("12.34 -56.78") << QPointF(-56.78, 12.34) << true;
    QTest::newRow("labelled-decimal") << QStringLiteral("Latitude 12.34 Longitude -56.78") << QPointF(-56.78, 12.34) << true;
    QTest::newRow("labelled-abbreviated") << QStringLiteral("Lat: 12.34 Lon: 56.78") << QPointF(56.78, 12.34) << true;
    QTest::newRow("labelled-bidi") << QStringLiteral("\u200eBreite -12.34 Länge 56.78\u202c") << QPointF(56.78, -12.34) << true;
    QTest::newRow("labelled-range") << QStringLiteral("Latitude 91.0 Longitude 12.0") << QPointF() << false;
    QTest::newRow("labelled-integer") << QStringLiteral("Latitude 12 Longitude 56.0") << QPointF() << false;
    QTest::newRow("labelled-extra-token") << QStringLiteral("Latitude 12.0 Longitude 56.0 extra") << QPointF() << false;
    QTest::newRow("labelled-invalid-first-hemisphere") << QStringLiteral("Latitude E12.0 Longitude N56.0") << QPointF() << false;
    QTest::newRow("labelled-double-space") << QStringLiteral("Latitude  12.0 Longitude 56.0") << QPointF() << false;
    QTest::newRow("labelled-mark-outside-space") << QStringLiteral("\u200e Latitude 12.34 Longitude 56.78") << QPointF(56.78, 12.34) << true;
    QTest::newRow("labelled-multiline") << QStringLiteral("Latitude 12.0\nLongitude 56.0") << QPointF() << false;
    QTest::newRow("decimal-commas") << QStringLiteral("(56,9500 24,1000)") << QPointF(24.1, 56.95) << true;
    QTest::newRow("hemisphere") << QStringLiteral("56° 57' N, 24° 6' E") << QPointF(24.1, 56.95) << true;
    QTest::newRow("geo-uri") << QStringLiteral("geo:56.95,24.1?z=17") << QPointF(24.1, 56.95) << true;
}

static void invalidCoordinateRows()
{
    QTest::newRow("longitude-limit") << QStringLiteral("56.95,181") << QPointF() << false;
    QTest::newRow("latitude-limit") << QStringLiteral("-91,24.1") << QPointF() << false;
    QTest::newRow("partial") << QStringLiteral("56.95") << QPointF() << false;
    QTest::newRow("address") << QStringLiteral("A-13") << QPointF() << false;
    QTest::newRow("invalid-plus-code") << QStringLiteral("QFVC9G8F+6XQ") << QPointF() << false;
}

static void mapMarkerRows()
{
    QTest::newRow("osm-alias") << QStringLiteral("https://osm.org/#map=16/56.95/24.1") << QPointF(24.1, 56.95) << true;
    QTest::newRow("osm-pasted-marker") << QStringLiteral("Place\nhttps://osm.org/?mlat=56.96&mlon=24.2")
                                      << QPointF(24.2, 56.96) << true;
    QTest::newRow("osm-query-comma") << QStringLiteral("https://www.openstreetmap.org/search?query=50.4513%2C30.5699")
                                    << QPointF(30.5699, 50.4513) << true;
    QTest::newRow("osm-query-space") << QStringLiteral("https://www.openstreetmap.org/search?query=50.4513%2030.5699")
                                    << QPointF(30.5699, 50.4513) << true;
    QTest::newRow("osm-query-form-space") << QStringLiteral("https://osm.org/search?query=%2B50.4513+-30.5699")
                                         << QPointF(-30.5699, 50.4513) << true;
    QTest::newRow("osm-query-marker-precedence") << QStringLiteral("https://osm.org/?query=50.45,30.56&mlat=56.96&mlon=24.2")
                                                 << QPointF(24.2, 56.96) << true;
    QTest::newRow("osm-coordinate-boundaries") << QStringLiteral("https://osm.org/?mlat=90&mlon=-180")
                                                << QPointF(-180, 90) << true;
    QTest::newRow("osm-query-fragment-precedence") << QStringLiteral("https://osm.org/?query=50.45,30.56#map=16/56.95/24.1")
                                                   << QPointF(24.1, 56.95) << true;
    QTest::newRow("osm-query-text") << QStringLiteral("https://osm.org/search?query=Amsterdam") << QPointF() << false;
    QTest::newRow("osm-query-range") << QStringLiteral("https://osm.org/search?query=91,30") << QPointF() << false;
    QTest::newRow("osm-query-non-finite")
        << QStringLiteral("https://osm.org/search?query=nan,30") << QPointF() << false;
    QTest::newRow("osm-query-duplicate") << QStringLiteral("https://osm.org/search?query=50,30&query=56,24") << QPointF() << false;
    QTest::newRow("osm-query-route") << QStringLiteral("https://osm.org/?query=50,30&route=1,2;3,4") << QPointF() << false;
    QTest::newRow("osmand-coordinate-boundaries")
        << QStringLiteral("https://osmand.net/map?lat=-90&lon=180") << QPointF(180, -90) << true;
    QTest::newRow("osmand-pin-non-finite")
        << QStringLiteral("https://osmand.net/map?pin=56.95,inf") << QPointF() << false;
}

static void shortlinkRows()
{
    QTest::newRow("osm-shortlink") << QStringLiteral("https://osm.org/go/0EEQsyfu?m")
                                  << QPointF(0.07344961166381836, 51.518261432647705) << true;
    QTest::newRow("osm-pasted-shortlink") << QStringLiteral("Place\nhttps://openstreetmap.org/go/TelHTB--?m")
                                         << QPointF(-115.213623046875, 40.58967590332031) << true;
    // Both spellings decode to the same point; Android compares it to the original marker approximately.
    const QPointF decodedShortlink(-106.62102732807398, 34.99390108510852);
    QTest::newRow("osm-modern-shortlink") << QStringLiteral("https://osm.org/go/TyFYuF6P~~-?m") << decodedShortlink << true;
    QTest::newRow("osm-legacy-shortlink") << QStringLiteral("https://osm.org/go/TyFYuF6P@@--?m=") << decodedShortlink << true;
}

static void invalidShortlinkRows()
{
    QTest::newRow("osm-false-host") << QStringLiteral("https://osm.org.evil.example/go/0EEQsyfu") << QPointF() << false;
    QTest::newRow("osm-user-info") << QStringLiteral("https://example.org@osm.org/go/0EEQsyfu") << QPointF() << false;
    QTest::newRow("osm-empty-shortlink") << QStringLiteral("https://osm.org/go/") << QPointF() << false;
    QTest::newRow("osm-invalid-shortlink") << QStringLiteral("https://osm.org/go/abc!def") << QPointF() << false;
    QTest::newRow("osm-excess-dashes") << QStringLiteral("https://osm.org/go/abc---") << QPointF() << false;
    QTest::newRow("osm-extra-path") << QStringLiteral("https://osm.org/go/abc/extra") << QPointF() << false;
    QTest::newRow("osm-excess-symbols") << QStringLiteral("https://osm.org/go/abcdefghijk") << QPointF() << false;
}

void CoordinateSearchTest::searchesCoordinates_data()
{
    QTest::addColumn<QString>("query");
    QTest::addColumn<QPointF>("expected");
    QTest::addColumn<bool>("valid");
    coordinateNotationRows();
    invalidCoordinateRows();
    mapMarkerRows();
    shortlinkRows();
    invalidShortlinkRows();
}

void CoordinateSearchTest::searchesCoordinates()
{
    QFETCH(QString, query);
    QFETCH(QPointF, expected);
    QFETCH(bool, valid);
    MapSearch search;
    search.setQuery(query);
    QVERIFY(!search.busy());
    QCOMPARE(search.rowCount(), valid ? 1 : 0);
    if (valid) {
        const auto role = search.roleNames().key("placeLocation");
        QVERIFY(QLineF(search.data(search.index(0), role).toPointF(), expected).length() < 0.000001);
    }
}

void CoordinateSearchTest::shortlinkZoom_data()
{
    QTest::addColumn<QString>("url");
    QTest::addColumn<int>("zoom");
    // GeoPointParserUtilTest and MapUtils.decodeShortLinkString in OsmAnd.
    QTest::newRow("android-two-dashes") << QStringLiteral("https://osm.org/go/TyFYuF6P--?m=") << 15;
    QTest::newRow("android-coarse") << QStringLiteral("https://osm.org/go/TyFS--") << 3;
    QTest::newRow("android-modern") << QStringLiteral("https://osm.org/go/TyFYuF6P~~-?m") << 20;
    QTest::newRow("android-legacy") << QStringLiteral("https://osm.org/go/TyFYuF6P@@--?m=") << 21;
    QTest::newRow("no-dashes") << QStringLiteral("https://osm.org/go/ABCDE") << 7;
    QTest::newRow("one-dash") << QStringLiteral("https://osm.org/go/ABCDE-") << 5;
    QTest::newRow("two-dashes") << QStringLiteral("https://osm.org/go/ABCDE--") << 6;
}

void CoordinateSearchTest::shortlinkZoom()
{
    QFETCH(QString, url);
    QFETCH(int, zoom);
    MapSearch search;
    search.setQuery(url);
    QCOMPARE(search.rowCount(), 1);
    QCOMPARE(search.resultPreferredZoom(0), zoom);
}

void CoordinateSearchTest::directTargetZoom_data()
{
    QTest::addColumn<QString>("input");
    QTest::addColumn<int>("zoom");
    QTest::newRow("geo-fractional") << QStringLiteral("geo:56.95,24.1?z=12.8") << 12;
    QTest::newRow("geo-zero-clamped") << QStringLiteral("geo:56.95,24.1?z=0") << 1;
    QTest::newRow("geo-fractional-zero-clamped") << QStringLiteral("geo:56.95,24.1?z=0.9") << 1;
    QTest::newRow("geo-duplicate-zoom") << QStringLiteral("geo:56.95,24.1?z=12&z=13") << 0;
    QTest::newRow("osmand-conflicting-zoom-keys")
        << QStringLiteral("https://osmand.net/map?lat=56.95&lon=24.1&z=12&zoom=13") << 0;
    QTest::newRow("osmand-duplicate-zoom") << QStringLiteral("https://osmand.net/map?lat=56.95&lon=24.1&z=12&z=13") << 0;
    QTest::newRow("osmand-route-zoom") << QStringLiteral("https://osmand.net/map?lat=56.95&lon=24.1&from=1,2&z=14") << 0;
    QTest::newRow("osmand-zoom-key") << QStringLiteral("https://osmand.net/map?lat=56.95&lon=24.1&zoom=13") << 13;
    QTest::newRow("osmand-pin-fragment")
        << QStringLiteral("Place\nhttps://osmand.net/map?pin=56.95,24.1#14/56.95/24.1") << 14;
    QTest::newRow("osmand-pin-fragment-zoom-only") << QStringLiteral("https://osmand.net/map?pin=56.95,24.1#14") << 14;
    QTest::newRow("osmand-pin-fragment-out-of-range") << QStringLiteral("https://osmand.net/map?pin=56.95,24.1#32") << 0;
    QTest::newRow("osmand-pin-fragment-invalid-coordinate")
        << QStringLiteral("https://osmand.net/map?pin=56.95,24.1#14/91/23") << 0;
    QTest::newRow("osm-marker-and-fragment")
        << QStringLiteral("https://openstreetmap.org/?mlat=56.96&mlon=24.2#map=15/56.95/24.1") << 15;
    QTest::newRow("osm-invalid-fragment-zoom")
        << QStringLiteral("https://openstreetmap.org/?mlat=56.96&mlon=24.2#map=bad/56.95/24.1") << 0;
    QTest::newRow("osm-invalid-fragment-coordinate")
        << QStringLiteral("https://openstreetmap.org/?mlat=56.96&mlon=24.2#map=15/91/24.1") << 0;
    QTest::newRow("osm-route-fragment")
        << QStringLiteral("https://openstreetmap.org/?mlat=56.96&mlon=24.2&route=1,2;3,4#map=15/56.95/24.1") << 0;
    QTest::newRow("osm-invalid-fragment-no-target")
        << QStringLiteral("https://openstreetmap.org/#map=bad/56.95/24.1") << -1;
    QTest::newRow("osm-shortlink") << QStringLiteral("https://osm.org/go/0EEQjE") << 10;
    QTest::newRow("osm-shortlink-one-dash") << QStringLiteral("https://osm.org/go/0EEQjE-") << 8;
    QTest::newRow("osm-shortlink-two-dashes") << QStringLiteral("https://osm.org/go/0EEQjE--") << 9;
    QTest::newRow("osm-shortlink-coarse") << QStringLiteral("https://osm.org/go/A") << 1;
    QTest::newRow("plain-coordinate-unspecified") << QStringLiteral("56.95,24.1") << 0;
}

void CoordinateSearchTest::directTargetZoom()
{
    QFETCH(QString, input);
    QFETCH(int, zoom);
    MapSearch search;
    const auto target = search.coordinateMapTarget(input);
    QCOMPARE(target.value(QStringLiteral("zoom"), -1).toInt(), zoom);
}

void CoordinateSearchTest::resultZoom()
{
    MapSearch search;
    const QList<QPair<QString, int>> linkZoomCases{
        {QStringLiteral("https://openstreetmap.org/#map=12.8/56/24"), 12},
        {QStringLiteral("https://openstreetmap.org/?mlat=56&mlon=24#map=9/91/23"), 0},
        {QStringLiteral("https://openstreetmap.org/?mlat=56&mlon=24&route=1,2;3,4#map=9/55/23"), 0},
        {QStringLiteral("https://osmand.net/map?pin=56,24&z=14#10/55/23"), 10},
        // Android takes pin zoom only from the fragment, never from z.
        {QStringLiteral("https://osmand.net/map?pin=56,24&z=14"), 0},
        {QStringLiteral("https://osmand.net/map?lat=56&lon=24#10/55/23"), 0},
        {QStringLiteral("https://osmand.net/map?lat=56&lon=24&from=1,2&z=14"), 0},
        {QStringLiteral("https://osmand.net/map?lat=56&lon=24&z=12&z=13"), 0},
        {QStringLiteral("https://osmand.net/map?lat=56&lon=24&z=12&zoom=13"), 0},
        {QStringLiteral("https://osmand.net/map?pin=56,24#14/91/23"), 0},
        {QStringLiteral("geo:56,24?z=11&z=bad"), 0},
        {QStringLiteral("Place\nhttps://osm.org/go/ABCDE\ngeo:1,2?z=12"), 7},
        {QStringLiteral("Place\ngeo:1,2?z=12\nhttps://openstreetmap.org/#map=9/55/23"), 12}
    };
    for (const auto &[link, zoom] : linkZoomCases) {
        QVERIFY2(search.coordinateLocation(link).isValid(), qPrintable(link));
        QCOMPARE(search.coordinateMapTarget(link).value(QStringLiteral("zoom"), -1).toInt(), zoom);
        search.setQuery(link);
        QTRY_COMPARE(search.rowCount(), 1);
        QCOMPARE(search.resultPreferredZoom(0), zoom);
    }
}

void CoordinateSearchTest::parsesNavigationLinks()
{
    const auto link = NavigationLink::parse(QUrl(QStringLiteral(
        "https://osmand.net/map/navigate?start=55.5%2C24.5&end=56%2C25&profile=bicycle"
        "&via=55.6%2C24.6%3Bbad%2C24%3B55.8%2C24.8&params=short_way%2Cwidth%3D1.2%2Cheight_obstacles%3Afalse"
        "#14/55.5/24.5")));
    QVERIFY(link);
    QCOMPARE(link->start, QGeoCoordinate(55.5, 24.5));
    QCOMPARE(link->end, QGeoCoordinate(56, 25));
    QCOMPARE(link->profile, QStringLiteral("bicycle"));
    QCOMPARE(link->stops, QList<QGeoCoordinate>({{55.6, 24.6}, {55.8, 24.8}}));
    QCOMPARE(link->parameters.size(), 3);
    QCOMPARE(link->parameters[0], qMakePair(QStringLiteral("short_way"), QStringLiteral("true")));
    QCOMPARE(link->parameters[1], qMakePair(QStringLiteral("width"), QStringLiteral("1.2")));
    QCOMPARE(link->parameters[2], qMakePair(QStringLiteral("height_obstacles"), QStringLiteral("false")));

    const auto noStart = NavigationLink::parse(QUrl(QStringLiteral(
        "http://www.osmand.net/map?end=0,0&start=91,25&via=55,24,1")));
    QVERIFY(noStart);
    QCOMPARE(noStart->end, QGeoCoordinate(0, 0));
    QVERIFY(!noStart->start.isValid() && noStart->stops.isEmpty());
    QVERIFY(NavigationLink::matches(QUrl(QStringLiteral("https://osmand.net/map/navigate"))));
    QVERIFY(!NavigationLink::parse(QUrl(QStringLiteral("https://osmand.net/map/navigate"))));
    QVERIFY(!NavigationLink::parse(QUrl(QStringLiteral("https://osmand.net/map?end=nan,1"))));
    QVERIFY(!NavigationLink::parse(QUrl(QStringLiteral("https://osmand.net/map?end=0,181"))));
    QVERIFY(!NavigationLink::parse(QUrl(QStringLiteral("https://fakeosmand.net/map?end=0,0"))));
    QVERIFY(!NavigationLink::parse(QUrl(QStringLiteral("https://osmand.net.example.org/map?end=0,0"))));
    QVERIFY(!NavigationLink::parse(QUrl(QStringLiteral("https://osmand.net/maps?end=0,0"))));
}

void CoordinateSearchTest::searchRankingStrictOrder()
{
    using Result = MapSearch::Result;
    const Result two{QStringLiteral("#2"), {}, {}, 100, true};
    const Result ten{QStringLiteral("#10"), {}, {}, 100, true};
    const Result closer{QStringLiteral("#10"), {}, {}, 99, true};
    Result moreWords = ten;
    moreWords.matchedWords = 1;
    Result address = ten;
    address.addressMatch = 1;
    Result nonPrefixAddress = address;
    nonPrefixAddress.prefix = false;
    Result nearNonPrefix = closer;
    nearNonPrefix.prefix = false;
    const Result alphabetic{QStringLiteral("A2"), {}, {}, 100, true};
    const Result overflow{QStringLiteral("#2147483648"), {}, {}, 100, true};
    const Result unknown{QStringLiteral("#3"), {}, {}, std::numeric_limits<double>::quiet_NaN(), true};
    const Result otherUnknown{QStringLiteral("#4"), {}, {}, std::numeric_limits<double>::quiet_NaN(), true};
    QVERIFY(two.comesBefore(ten));
    QVERIFY(!ten.comesBefore(two));
    QVERIFY(closer.comesBefore(two));
    QVERIFY(moreWords.comesBefore(two));
    QVERIFY(moreWords.comesBefore(address));
    QVERIFY(nonPrefixAddress.comesBefore(ten));
    QVERIFY(ten.comesBefore(nearNonPrefix));
    QVERIFY(alphabetic.comesBefore(ten));
    QVERIFY(overflow.comesBefore(ten));
    QVERIFY(ten.comesBefore(unknown));
    QVERIFY(!unknown.comesBefore(ten));
    QVERIFY(unknown.comesBefore(otherUnknown));

    QList<MapSearch::Result> ranked;
    for (const auto &candidate : {otherUnknown, ten, unknown, overflow}) {
        const auto place = std::lower_bound(ranked.begin(), ranked.end(), candidate,
            [](const auto &a, const auto &b) { return a.comesBefore(b); });
        ranked.insert(place, candidate);
    }
    QCOMPARE(ranked.at(0).title, overflow.title);
    QCOMPARE(ranked.at(1).title, ten.title);
    QCOMPARE(ranked.at(2).title, unknown.title);
    QCOMPARE(ranked.at(3).title, otherUnknown.title);
    // Every pair must agree with the strict order above, including the NaN distances.
    for (qsizetype i = 0; i < ranked.size(); ++i)
        for (qsizetype j = 0; j < ranked.size(); ++j)
            QCOMPARE(ranked.at(i).comesBefore(ranked.at(j)), i < j);
}

void CoordinateSearchTest::resolvesNearbyShortPlusCodeAgainstMapCenter()
{
    MapSearch search;
    const QPointF mapCenter(24.159547, 56.92607);
    const QPointF selectedPlace(24.1617, 56.9251);
    const QString shortCode = QStringLiteral("26+3M4");
    // The two origins resolve the same suffix to adjacent 0.05-degree latitude bands.
    search.setCenter(selectedPlace);
    QCOMPARE(search.coordinateLocation(shortCode).toPointF(), QPointF(24.161703125, 56.9001375));

    search.setCenter(mapCenter);
    QObject nearbyPage;
    // SearchPage.qml passes nearbyOrigin !== null || useMapCenter.
    search.beginOriginSession(&nearbyPage, selectedPlace, true);
    QCOMPARE(search.resultOrigin(), selectedPlace);
    QVERIFY(search.searchUsesMapCenter());
    QCOMPARE(search.coordinateLocation(shortCode).toPointF(), QPointF(24.161703125, 56.9501375));
}

void CoordinateSearchTest::acceptsExcessPlusCodePrecision()
{
    const auto supported = CoordinateFormats::parseGrid(QStringLiteral("849VCWC8+R9CFGHJ"));
    QVERIFY(supported);
    MapSearch search;
    search.setCenter(QPointF(-122.084, 37.422));
    const auto locationRole = search.roleNames().key("placeLocation");
    for (const auto &code : {QStringLiteral("849VCWC8+R9CFGHJWX"), QStringLiteral("CWC8+R9CFGHJWX")}) {
        search.setQuery(code);
        QCOMPARE(search.rowCount(), 1);
        QCOMPARE(search.data(search.index(0), locationRole).toPointF(), *supported);
        QVERIFY(!search.canSearchMore());
    }
    for (const auto &code : {QStringLiteral("849VCWC8+R9CFGHJW!"), QStringLiteral("CWC8+R9CFGHJW!")}) {
        search.setQuery(code);
        QCOMPARE(search.rowCount(), 0);
    }
}

void CoordinateSearchTest::completesEmptyQuickActionAddressWithoutCollection_data()
{
    QTest::addColumn<QPointF>("point");
    QTest::newRow("valid-point") << QPointF(-1.089, 50.8123);
    QTest::newRow("out-of-range") << QPointF(181, 91);
}

void CoordinateSearchTest::completesEmptyQuickActionAddressWithoutCollection()
{
    QFETCH(QPointF, point);
    MapSearch search;
    QSignalSpy addressReady(&search, &MapSearch::quickActionAddressReady);
    search.lookupQuickActionAddress(point, 47);
    QTRY_COMPARE(addressReady.size(), 1);
    QCOMPARE(addressReady.first().at(0).toInt(), 47);
    QVERIFY(addressReady.first().at(1).toString().isEmpty());
}

QTEST_GUILESS_MAIN(CoordinateSearchTest)
#include "CoordinateSearchTest.moc"
