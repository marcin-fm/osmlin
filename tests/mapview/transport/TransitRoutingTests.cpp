#include <OsmAndCore/QtExtensions.h>

#include "PublicTransportTest.h"
#include "mapview/TestSupport.h"
#include "map/MapView.h"
#include "map/transit/TransitStopLookup.h"
#include "routing/RouteProvider.h"
#include "settings/ApplicationProfiles.h"

#include <QDir>
#include <QtMath>
#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QSettings>
#include <QPromise>
#include <QSemaphore>
#include <QScopeGuard>
#include <QTemporaryDir>
#include <QtTest>

#include <algorithm>
#include <cmath>
#include <thread>

#include <OsmAndCore/ObfsCollection.h>

using namespace MapViewTestSupport;

static void compareTransitWorker(const QUrl &file, QPointF start, QPointF end, const RouteProvider::Route &plan)
{
    RouteProvider::Options options;
    options.progress = std::make_shared<RouteProvider::ApproximationProgress>();
    const auto result = RouteProvider::calculate({file}, start, end, RouteProvider::transitProfile, {}, options);
    QVERIFY2(result.error.isEmpty(), qPrintable(result.error));
    QCOMPARE(result.transit.size(), plan.transit.size());
    for (qsizetype i = 0; i < plan.transit.size(); ++i) {
        const auto &trip = result.transit.at(i);
        const auto &expected = plan.transit.at(i);
        QCOMPARE(trip.duration, expected.duration);
        QCOMPARE(trip.walkingDistance, expected.walkingDistance);
        QCOMPARE(trip.transfers, expected.transfers);
        QCOMPARE(trip.legs.size(), expected.legs.size());
        for (qsizetype j = 0; j < trip.legs.size(); ++j) {
            const auto &a = trip.legs.at(j);
            const auto &b = expected.legs.at(j);
            QCOMPARE(a.start, b.start);
            QCOMPARE(a.end, b.end);
            QCOMPARE(a.from, b.from);
            QCOMPARE(a.to, b.to);
            QCOMPARE(a.type, b.type);
            QCOMPARE(a.line, b.line);
            QCOMPARE(a.stops, b.stops);
            QCOMPARE(a.distance, b.distance);
            QCOMPARE(a.duration, b.duration);
            QCOMPARE(a.paths, b.paths);
            QCOMPARE(a.estimated, b.estimated);
            QCOMPARE(a.colorAttribute, b.colorAttribute);
            QCOMPARE(a.stopLocations, b.stopLocations);
            QCOMPARE(a.interval, b.interval);
            QCOMPARE(a.transferTime, b.transferTime);
            QCOMPARE(a.stopNames, b.stopNames);
        }
    }
}

namespace {
struct TransitJourney
{
    const QUrl file = QUrl::fromLocalFile(QDir(QStringLiteral(OSMLIN_ROUTING_FIXTURES))
                                            .filePath(QStringLiteral("Routing_test_archive.obf")));
    const QPointF start{35.3072, 45.7406};
    const QPointF end{35.3248, 45.7479};
};
}

void PublicTransportTest::routesPublicTransportOffline()
{
    const auto [file, start, end] = TransitJourney{};
    const auto plan = RouteProvider::calculate({file}, start, end, RouteProvider::transitProfile);
    QVERIFY2(plan.error.isEmpty(), qPrintable(plan.error));
    compareTransitWorker(file, start, end, plan);
    if (QTest::currentTestFailed())
        return;
    RoutePlanner planner;
    planner.setMaps({file});
    planner.setProfile(RouteProvider::transitProfile);
    planner.beginFrom(start);
    planner.choosePoint(end);
    QTRY_COMPARE_WITH_TIMEOUT(planner.state(), RoutePlanner::Ready, 15000);
    QCOMPARE(plan.transit.size(), 1);
    const auto choices = planner.transitChoices();
    QCOMPARE(choices.size(), plan.transit.size());
    const auto choice = choices.first().toMap();
    const auto &itinerary = plan.transit.first();
    QVERIFY(qAbs(choice.value(QStringLiteral("duration")).toDouble() - itinerary.duration) < 0.01);
    QVERIFY(qAbs(choice.value(QStringLiteral("walkingDistance")).toDouble() - itinerary.walkingDistance) < 0.01);
    const QPointF intermediate(35.315, 45.744);
    QVERIFY(planner.quickActionPoint(intermediate, 3));
    QTRY_COMPARE_WITH_TIMEOUT(planner.state(), RoutePlanner::Ready, 15000);
    QCOMPARE(planner.stops(), QList<QPointF>{intermediate});
    QVERIFY(planner.quickActionRemoveNext());
    QTRY_COMPARE_WITH_TIMEOUT(planner.state(), RoutePlanner::Ready, 15000);
    QVERIFY(planner.stops().isEmpty());
    QVERIFY(plan.points.isEmpty());
    QCOMPARE(itinerary.transfers, 0);
    QVERIFY(itinerary.duration > 0);
    QVERIFY(itinerary.walkingDistance > 0);
    QCOMPARE(itinerary.legs.size(), 3);
    QCOMPARE(itinerary.legs.first().start, start);
    QVERIFY(itinerary.legs.first().walking());
    const auto &ride = itinerary.legs.at(1);
    QCOMPARE(ride.type, QStringLiteral("bus"));
    QCOMPARE(ride.line, QStringLiteral("63"));
    QCOMPARE(ride.colorAttribute, QStringLiteral("subwayTextBlueColor"));
    QCOMPARE(ride.from, QStringLiteral("S-Bahnhof Strehlen"));
    QCOMPARE(ride.to, QStringLiteral("Karcherallee"));
    QCOMPARE(ride.stops, 2);
    QCOMPARE(ride.transferTime, 0);
    QCOMPARE(ride.stopLocations.size(), 3);
    QCOMPARE(ride.stopNames.size(), 3);
    QCOMPARE(ride.stopNames.first(), ride.from);
    QCOMPARE(ride.stopNames.last(), ride.to);
    QCOMPARE(ride.stopLocations.first(), ride.start);
    QCOMPARE(ride.stopLocations.last(), ride.end);
    QVERIFY(ride.stopLocations.at(1) != ride.start);
    QVERIFY(ride.stopLocations.at(1) != ride.end);
    QCOMPARE(itinerary.legs.first().end, ride.start);
    QVERIFY(ride.distance > 0);
    QVERIFY(ride.duration > 0);
    QVERIFY(!ride.paths.isEmpty());
    QVERIFY(ride.paths.first().size() > 2);
    QVERIFY(!ride.estimated);
    QVERIFY(itinerary.legs.last().walking());
    QCOMPARE(itinerary.legs.last().start, ride.end);
    QCOMPARE(itinerary.legs.last().end, end);
    const auto &access = itinerary.legs.first();
    const auto &egress = itinerary.legs.last();
    QVERIFY(!access.estimated || !egress.estimated);
    for (const auto *walk : {&access, &egress}) {
        QCOMPARE(walk->paths.size(), 1);
        const auto &path = walk->paths.first();
        QVERIFY(path.size() >= 2);
        if (walk->estimated)
            QCOMPARE(path, (QList<QPointF>{walk->start, walk->end}));
        else
            QVERIFY((path != QList<QPointF>{walk->start, walk->end}));
    }
    QVERIFY(qAbs(itinerary.walkingDistance - access.distance - egress.distance) < 0.01);
    QVERIFY(qAbs(itinerary.duration - access.duration - ride.duration - egress.duration) < 0.01);
}

void PublicTransportTest::rejectsMissingTransitCoverage()
{
    const auto [file, start, end] = TransitJourney{};
    const auto noMaps = RouteProvider::calculate({}, start, end, RouteProvider::transitProfile);
    QVERIFY(!noMaps.error.isEmpty());
    QVERIFY(noMaps.transit.isEmpty());
    const auto noCoverage = RouteProvider::calculate({file}, {24.10, 56.95}, {24.20, 56.95},
                                                     RouteProvider::transitProfile);
    QVERIFY(!noCoverage.error.isEmpty());
    QVERIFY(noCoverage.transit.isEmpty());
}

void PublicTransportTest::restrictsTransitAlternatives()
{
    const auto [file, start, end] = TransitJourney{};
    RouteProvider::Options noBuses;
    noBuses.switches.insert(QStringLiteral("avoid_bus"), true);
    const auto withoutBus = RouteProvider::calculate({file}, start, end, RouteProvider::transitProfile, {}, noBuses);
    for (const auto &alternative : withoutBus.transit) {
        for (const auto &leg : alternative.legs)
            QVERIFY(leg.type != QLatin1String("bus"));
    }
    RouteProvider::Options noTransfers;
    noTransfers.numericChoices.insert(QStringLiteral("max_num_changes"), QStringLiteral("0.0"));
    const auto direct = RouteProvider::calculate({file}, start, end, RouteProvider::transitProfile, {}, noTransfers);
    QVERIFY2(!direct.transit.isEmpty(), qPrintable(direct.error));
    for (const auto &alternative : direct.transit)
        QCOMPARE(alternative.transfers, 0);
}

void PublicTransportTest::rejectsIntermediateTransitDestination()
{
    const auto [file, start, end] = TransitJourney{};
    const QPointF intermediate(35.315, 45.744);
    const auto withStop = RouteProvider::calculate({file}, start, end, RouteProvider::transitProfile,
                                                   {intermediate});
    QCOMPARE(withStop.error, QCoreApplication::translate(
                                "RouteProvider", "Public transport does not support intermediate destinations."));
    QVERIFY(withStop.transit.isEmpty());
    QVERIFY(withStop.points.isEmpty());
}
