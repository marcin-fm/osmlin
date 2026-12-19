#include <OsmAndCore/QtExtensions.h>

#include "LocationTest.h"
#include "location/MapLocation.h"
#include "mapview/location/TestPositionSource.h"

#include <QDateTime>
#include <QtTest>

using namespace MapViewTestSupport;

void LocationTest::nestedIdenticalSimulatedFixPreservesNotifications()
{
    MapLocation location(new TestPositionSource);
    location.beginSimulation();
    QVERIFY(location.following());
    QGeoPositionInfo fix({56.9, 24.1}, QDateTime::currentDateTimeUtc());
    fix.setAttribute(QGeoPositionInfo::GroundSpeed, 12.5);
    QStringList events;
    int navigationCount = 0;
    QSignalSpy centers(&location, &MapLocation::centerRequested);
    QVERIFY(centers.isValid());
    connect(&location, &MapLocation::positionForNavigation, &location,
            [&](const QGeoPositionInfo &received, bool estimated) {
        events.append(QStringLiteral("navigation"));
        QVERIFY(!estimated);
        QCOMPARE(received, fix);
        if (++navigationCount == 1)
            location.setSimulatedFix(received);
    });
    connect(&location, &MapLocation::displaySpeedChanged, &location,
            [&] { events.append(QStringLiteral("speed")); });
    connect(&location, &MapLocation::fixChanged, &location,
            [&] { events.append(QStringLiteral("fix")); });
    connect(&location, &MapLocation::centerRequested, &location,
            [&](const QGeoCoordinate &coordinate, float) {
        QCOMPARE(coordinate, fix.coordinate());
        events.append(QStringLiteral("center"));
    });

    location.setSimulatedFix(fix);
    QCOMPARE(location.fix(), fix);
    QCOMPARE(location.displaySpeed(), 12.5);
    QCOMPARE(navigationCount, 1);
    QCOMPARE(centers.size(), 1);
    QCOMPARE(events, QStringList({QStringLiteral("navigation"), QStringLiteral("center"),
                                  QStringLiteral("speed"), QStringLiteral("fix")}));
}

void LocationTest::nestedSupersedingSimulatedFixWins()
{
    MapLocation location(new TestPositionSource);
    location.beginSimulation();
    QVERIFY(location.following());
    QGeoPositionInfo first({56.9, 24.1}, QDateTime::currentDateTimeUtc());
    first.setAttribute(QGeoPositionInfo::GroundSpeed, 12.5);
    QGeoPositionInfo replacement({56.91, 24.11}, first.timestamp().addSecs(1));
    replacement.setAttribute(QGeoPositionInfo::GroundSpeed, 23.0);
    QStringList events;
    QSignalSpy centers(&location, &MapLocation::centerRequested);
    QVERIFY(centers.isValid());
    connect(&location, &MapLocation::positionForNavigation, &location,
            [&](const QGeoPositionInfo &received, bool) {
        events.append(received == first ? QStringLiteral("navigation-first") : QStringLiteral("navigation-replacement"));
        if (received == first)
            location.setSimulatedFix(replacement);
    });
    connect(&location, &MapLocation::displaySpeedChanged, &location,
            [&] { events.append(QStringLiteral("speed")); });
    connect(&location, &MapLocation::fixChanged, &location,
            [&] { events.append(QStringLiteral("fix")); });
    connect(&location, &MapLocation::centerRequested, &location,
            [&](const QGeoCoordinate &coordinate, float) {
        QCOMPARE(coordinate, replacement.coordinate());
        events.append(QStringLiteral("center"));
    });

    location.setSimulatedFix(first);
    QCOMPARE(location.fix(), replacement);
    QCOMPARE(location.displaySpeed(), 23.0);
    QCOMPARE(centers.size(), 1);
    QCOMPARE(events, QStringList({QStringLiteral("navigation-first"), QStringLiteral("navigation-replacement"),
                                  QStringLiteral("center"), QStringLiteral("speed"), QStringLiteral("fix")}));
}
