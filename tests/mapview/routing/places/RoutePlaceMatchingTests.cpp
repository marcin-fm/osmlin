#include <OsmAndCore/QtExtensions.h>

#include "MapViewTest.h"
#include "RouteProximityTest.h"
#include "places/Favorites.h"
#include "routing/RouteAlarm.h"
#include "routing/RouteProjection.h"
#include "routing/RouteProximity.h"
#include "routing/places/RoutePlaces.h"
#include "settings/ApplicationProfiles.h"

#include <QGeoCoordinate>
#include <QtTest>

#include <limits>

void MapViewTest::recognizesRouteAlarms()
{
    using RouteProvider::AlarmType;
    using RouteProvider::pointAlarm;
    QVERIFY(pointAlarm("highway", "speed_camera") == AlarmType::SpeedCamera);
    QVERIFY(pointAlarm("highway", "stop") == AlarmType::Stop);
    QVERIFY(pointAlarm("enforcement", "traffic_signals") == AlarmType::RedLightCamera);
    QVERIFY(pointAlarm("barrier", "toll_booth") == AlarmType::TollBooth);
    QVERIFY(pointAlarm("barrier", "border_control") == AlarmType::BorderControl);
    QVERIFY(pointAlarm("traffic_calming", "hump") == AlarmType::TrafficCalming);
    QVERIFY(pointAlarm("hazard", "animal_crossing") == AlarmType::Hazard);
    QVERIFY(pointAlarm("railway", "level_crossing") == AlarmType::RailwayCrossing);
    QVERIFY(pointAlarm("crossing", "uncontrolled") == AlarmType::PedestrianCrossing);
    QVERIFY(!pointAlarm("railway", "crossing"));
    QVERIFY(!pointAlarm("traffic_calming", "island"));
    QVERIFY(!pointAlarm("traffic_calming", "choked_island"));
    QVERIFY(!pointAlarm("traffic_calming", "painted_island"));
    QVERIFY(!RouteProvider::alarmName(AlarmType::Tunnel).isEmpty());
}

void MapViewTest::findsFavoritesNearRoute()
{
    // Distances differ as doubles but collapse to the same Android float.
    // Stable ordering must retain input order rather than reorder the pair.
    const QList<RouteProximity::Place> roundedPair{
        {QStringLiteral("Slightly farther"), {}, {0.005, 0.000200000001}},
        {QStringLiteral("Slightly nearer"), {}, {0.005, 0.0002}},
    };
    const auto rounded = RouteProximity::find({{0, 0}, {0.01, 0}}, roundedPair, 50);
    QCOMPARE(rounded.size(), 2);
    QCOMPARE(static_cast<float>(rounded.at(0).deviation), static_cast<float>(rounded.at(1).deviation));
    QCOMPARE(rounded.at(0).place.title, QStringLiteral("Slightly farther"));
    QCOMPARE(rounded.at(1).place.title, QStringLiteral("Slightly nearer"));

    // Both positions project onto the equatorial edge. Android's MapUtils
    // distance is a double, but WaypointHelper stores it in a float before
    // stable sorting. A double comparator would reverse this real pair.
    constexpr double earthRadius = 6'372'800.0;
    const auto androidDistance = [](double latitude) {
        return 2 * earthRadius * std::asin(std::sin(qDegreesToRadians(latitude) / 2));
    };
    const double farther = androidDistance(0.000200000001);
    const double nearer = androidDistance(0.0002);
    QVERIFY(farther > nearer);
    QCOMPARE(static_cast<float>(farther), static_cast<float>(nearer));
    QCOMPARE(rounded.at(0).deviation, double(static_cast<float>(farther)));
    QCOMPARE(rounded.at(1).deviation, double(static_cast<float>(nearer)));

    QTemporaryDir orderDir;
    QVERIFY(orderDir.isValid());
    QSettings orderSettings(orderDir.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    Favorites orderFavorites(orderDir.filePath(QStringLiteral("favorites.gpx")));
    ApplicationProfiles orderProfiles(orderSettings);
    RoutePlaces orderPlaces(orderSettings, orderProfiles, orderFavorites);
    orderPlaces.m_matches = rounded;
    orderPlaces.publish();
    QCOMPARE(orderPlaces.places().size(), 2);
    QCOMPARE(orderPlaces.places().at(0).toMap().value(QStringLiteral("title")).toString(),
             QStringLiteral("Slightly farther"));
    QCOMPARE(orderPlaces.places().at(1).toMap().value(QStringLiteral("title")).toString(),
             QStringLiteral("Slightly nearer"));
}

void RouteProximityTest::roundsAndroidEdges()
{
    // At the equator the two distance models round to different metres.
    // The scan adds each rounded edge, so the difference accumulates across
    // densely sampled GPX tracks and can cross an announcement threshold.
    const QGeoCoordinate edgeStart(0, 0), edgeEnd(0, 0.001);
    QCOMPARE(qRound(RouteProjection::androidDistance(edgeStart, edgeEnd)), 111);
    QCOMPARE(qRound(edgeStart.distanceTo(edgeEnd)), 111);
    const QGeoCoordinate north(0.001, 0);
    QCOMPARE(qRound(RouteProjection::androidDistance(edgeStart, north)), 111);
    QCOMPARE(qRound(edgeStart.distanceTo(north)), 111);
    const QGeoCoordinate longNorth(0.01, 0);
    QCOMPARE(qRound(RouteProjection::androidDistance(edgeStart, longNorth)), 1106);
    QCOMPARE(qRound(edgeStart.distanceTo(longNorth)), 1112);
    QCOMPARE(RouteProjection::androidDistance(edgeStart, edgeStart), 0.0f);
}

void RouteProximityTest::matchesFavoritesAcrossDateline()
{
    const QList<QPointF> route{{0, 0}, {0.01, 0}, {0.02, 0}};
    const QList<RouteProximity::Place> places{
        {QStringLiteral("Second"), {}, {0.015, 0.0001}},
        {QStringLiteral("Far away"), {}, {0.005, 0.01}},
        {QStringLiteral("First right"), {}, {0.005, -0.0002}},
        {QStringLiteral("First left"), {}, {0.004, 0.0003}},
        {QStringLiteral("Invalid"), {}, {0.005, 100}},
    };
    const auto matches = RouteProximity::find(route, places, 50);
    QCOMPARE(matches.size(), 3);
    QCOMPARE(matches.at(0).place.title, QStringLiteral("First right"));
    QCOMPARE(matches.at(0).routeIndex, 1);
    QVERIFY(matches.at(0).right);
    QVERIFY(qAbs(matches.at(0).deviation - 22.2) < 0.5);
    QCOMPARE(matches.at(1).place.title, QStringLiteral("First left"));
    QCOMPARE(matches.at(1).routeIndex, matches.at(0).routeIndex);
    QVERIFY(static_cast<float>(matches.at(0).deviation)
            < static_cast<float>(matches.at(1).deviation));
    QVERIFY(!matches.at(1).right);
    QCOMPARE(matches.at(2).routeIndex, 2);
    QVERIFY(RouteProximity::find(route, places, -1).isEmpty());

    const QList<QPointF> dateline{{179.99, 0}, {-179.99, 0}};
    const auto crossing = RouteProximity::find(
        dateline, {{QStringLiteral("Dateline"), {}, {179.999, -0.0002}}}, 50);
    QCOMPARE(crossing.size(), 1);
    QVERIFY(crossing.first().right);
    QVERIFY(qAbs(crossing.first().deviation - 22.2) < 0.5);
}

void RouteProximityTest::usesFloatForRadiusAndClosestLeg()
{
    // The radius check uses the rounded distance, not the original double.
    constexpr double androidMetresPerDegree = 6'372'800.0 * qDegreesToRadians(1.0);
    const auto exact = 0.0002 * androidMetresPerDegree;
    const auto roundedDistance = double(static_cast<float>(exact));
    QVERIFY(exact != roundedDistance);
    const auto boundary = (exact + roundedDistance) / 2;
    const auto boundaryMatches = RouteProximity::find({{0, 0}, {0.01, 0}},
        {{QStringLiteral("Boundary"), {}, {0.005, 0.0002}}}, boundary);
    QVERIFY((exact <= boundary) != (roundedDistance <= boundary));
    QCOMPARE(!boundaryMatches.isEmpty(), roundedDistance <= boundary);

    // Two nearly equidistant parallel legs exercise Android's running-float
    // comparison rather than a double-precision minimum.
    const QList<QPointF> closeLegs{{0, 0}, {0.01, 0}, {0.01, 0.0004}, {0, 0.0004}};
    const auto middle = RouteProximity::find(closeLegs,
        {{QStringLiteral("Middle"), {}, {0.005, 0.000200000001}}}, 50);
    QCOMPARE(middle.size(), 1);
    const double firstDistance = 0.000200000001 * androidMetresPerDegree;
    const double lastDistance = (0.0004 - 0.000200000001) * androidMetresPerDegree;
    QVERIFY(lastDistance < firstDistance);
    QVERIFY(lastDistance >= double(static_cast<float>(firstDistance)));
    QCOMPARE(middle.first().routeIndex, 1);

    // At this latitude Qt reports less than 500 m, while Android's radius
    // puts the waypoint just outside the corridor.
    constexpr double outsideLatitude = 0.0044965;
    QVERIFY(QGeoCoordinate(outsideLatitude, 0.005).distanceTo({0, 0.005}) < 500);
    const QList<QPointF> radiusRoute{{0, 0}, {0.01, 0}};
    QVERIFY(RouteProximity::find(radiusRoute,
        {{QStringLiteral("Outside"), {}, {0.005, outsideLatitude}}}, 500).isEmpty());
    QCOMPARE(RouteProximity::find(radiusRoute,
        {{QStringLiteral("Inside"), {}, {0.005, 0.0044952}}}, 500).size(), 1);
}

void MapViewTest::handlesDegenerateRouteLegs()
{
    const QList<QPointF> route{{10, 20}, {10, 20}, {10, 20.005}};
    const QList<RouteProximity::Place> places{
        {QStringLiteral("Repeated vertex"), {}, {10, 20}},
        {QStringLiteral("Later leg"), {}, {10, 20.0025}},
    };

    const auto matches = RouteProximity::find(route, places, 1);
    QCOMPARE(matches.size(), 2);
    QCOMPARE(matches.at(0).place.title, QStringLiteral("Repeated vertex"));
    QCOMPARE(matches.at(0).routeIndex, 1);
    QCOMPARE(matches.at(0).deviation, 0.0);
    QVERIFY(!matches.at(0).right);
    QCOMPARE(matches.at(1).place.title, QStringLiteral("Later leg"));
    QCOMPARE(matches.at(1).routeIndex, 2);
    QCOMPARE(matches.at(1).deviation, 0.0);
    QVERIFY(!matches.at(1).right);

    QVERIFY(RouteProximity::find({{10, 20}}, places, 1).isEmpty());
    QVERIFY(RouteProximity::find(route, places, std::numeric_limits<double>::quiet_NaN()).isEmpty());
}
