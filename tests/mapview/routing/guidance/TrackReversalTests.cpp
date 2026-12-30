#include <OsmAndCore/QtExtensions.h>

#include "MapViewTest.h"
#include "mapview/routing/TrackTargetTest.h"
#include "routing/RoutePlanner.h"
#include "routing/RouteProvider.h"

#include <QByteArray>
#include <QDateTime>
#include <QtTest>

#include <OsmAndCore/GpxDocument.h>
#include <OsmAndCore/Utilities.h>
#include <cmath>

void MapViewTest::reversesOrdinaryTrackDestination_data()
{
    QTest::addColumn<double>("offset");
    QTest::addColumn<bool>("moves");
    QTest::newRow("near") << 0.00005 << true;
    QTest::newRow("far") << 0.00015 << false;
    QTest::newRow("just-under-10m") << 0.000089906 << true;
    QTest::newRow("just-over-10m") << 0.000089908 << false;
    QTest::newRow("exactly-10m") << (10.0 / (6372800.0 * std::acos(-1.0) / 180.0)) << false;
}

void MapViewTest::reversesOrdinaryTrackDestination()
{
    QFETCH(double, offset);
    QFETCH(bool, moves);
    using Document = OsmAnd::GpxDocument;
    auto document = std::make_shared<Document>();
    auto track = std::make_shared<Document::Track>();
    auto segment = std::make_shared<Document::TrkSegment>();
    const QPointF first(0, 0), last(0.01, 0);
    for (const auto &point : {first, QPointF(0.005, 0), last}) {
        auto entry = std::make_shared<Document::WptPt>();
        entry->position = {point.y(), point.x()};
        segment->points.append(entry);
    }
    track->segments.append(segment);
    document->tracks.append(track);
    const QPointF destination(last.x(), offset);
    const double distance = OsmAnd::Utilities::distance(last.x(), last.y(), destination.x(), destination.y());
    if (QByteArray(QTest::currentDataTag()) == "exactly-10m")
        QCOMPARE(distance, 10.0);
    else
        QVERIFY(moves ? distance < 10 : distance > 10);

    RoutePlanner planner;
    planner.setProfile(RouteProvider::aircraftProfile);
    const QGeoPositionInfo fix({0, 0.001}, QDateTime::currentDateTimeUtc());
    QVERIFY(planner.followTrack({document}, fix));
    QTRY_COMPARE(planner.state(), RoutePlanner::Ready);
    QTRY_VERIFY(!planner.m_calculationLifecycle.scheduler.m_busy);
    QVERIFY(planner.quickActionPoint(destination, 1));
    QTRY_COMPARE(planner.state(), RoutePlanner::Ready);
    QTRY_VERIFY(!planner.m_calculationLifecycle.scheduler.m_busy);
    QCOMPARE(planner.m_planning.targets.m_end, destination);
    const auto originalStart = planner.trackFollowingState().approachState().start();
    planner.reverse();
    QCOMPARE(planner.m_planning.targets.m_end, moves ? first : destination);
    QCOMPARE(planner.trackFollowingState().approachState().start(), originalStart);
    QTRY_VERIFY(!planner.m_calculationLifecycle.scheduler.m_busy);
}

void MapViewTest::reversalYieldsToTargetObserver_data()
{
    QTest::addColumn<QString>("boundary");
    QTest::addColumn<bool>("destroy");
    for (const auto name : {"stops", "destination", "track-destination", "track"}) {
        QTest::newRow(qPrintable(QString::fromLatin1(name) + "-replace")) << QString::fromLatin1(name) << false;
        QTest::newRow(qPrintable(QString::fromLatin1(name) + "-delete")) << QString::fromLatin1(name) << true;
    }
}

void MapViewTest::reversalYieldsToTargetObserver()
{
    QFETCH(QString, boundary);
    QFETCH(bool, destroy);
    auto owner = std::make_unique<RoutePlanner>();
    auto *planner = owner.get();
    planner->m_state = RoutePlanner::Ready;
    planner->m_planning.targets.m_destinationSet = true;
    planner->m_planning.targets.m_end = {0.01, 0};
    using Signal = void (RoutePlanner::*)();
    Signal signal = &RoutePlanner::nextTargetChanged;
    if (boundary.startsWith("track")) {
        using Document = OsmAnd::GpxDocument;
        auto document = std::make_shared<Document>();
        auto track = std::make_shared<Document::Track>();
        auto segment = std::make_shared<Document::TrkSegment>();
        for (const double longitude : {0.0, 0.01}) {
            auto point = std::make_shared<Document::WptPt>();
            point->position = {0, longitude};
            segment->points.append(point);
        }
        track->segments.append(segment);
        document->tracks.append(track);
        planner->trackFollowingState().setSelection({document});
        if (boundary == "track")
            signal = &RoutePlanner::trackChanged;
    } else if (boundary == "stops") {
        planner->m_planning.targets.m_stops = {{0.003, 0}, {0.006, 0}};
        signal = &RoutePlanner::stopsChanged;
    }

    bool observed = false;
    connect(planner, signal, this, [&] {
        observed = true;
        if (destroy)
            owner.reset();
        else
            planner->beginTo({4, 3}, {});
    }, Qt::SingleShotConnection);
    planner->reverse();
    QVERIFY(observed);
    if (destroy) {
        QVERIFY(!owner);
        return;
    }
    QCOMPARE(planner->state(), RoutePlanner::PickStart);
    QCOMPARE(planner->nextTarget(), QGeoCoordinate(3, 4));
    QVERIFY(!planner->followingTrack());
    QVERIFY(!planner->m_calculationLifecycle.scheduler.m_busy);
}

namespace {
struct ReversalTrack
{
    using Document = OsmAnd::GpxDocument;
    const QPointF a{0, 0}, b{0.01, 0}, c{0.02, 0}, d{0.03, 0};
    static std::shared_ptr<Document::WptPt> makePoint(const QPointF &point)
    {
        auto entry = std::make_shared<Document::WptPt>();
        entry->position = {point.y(), point.x()};
        return entry;
    }
    std::shared_ptr<Document> document = std::make_shared<Document>();
    std::shared_ptr<Document::Track> track = std::make_shared<Document::Track>();
    std::shared_ptr<Document::TrkSegment> first = std::make_shared<Document::TrkSegment>();
    std::shared_ptr<Document::TrkSegment> second = std::make_shared<Document::TrkSegment>();

    ReversalTrack()
    {
        first->points = {makePoint(a), makePoint(b)};
        second->points = {makePoint(c), makePoint(d)};
        track->segments = {first, second};
        document->tracks.append(track);
    }

    void addRoute()
    {
        auto rte = std::make_shared<Document::Route>();
        rte->points = {makePoint(a), makePoint(d)};
        document->routes.append(rte);
    }
};
}

void MapViewTest::reversesOrdinaryTrackDestinationVariants()
{
    using Document = OsmAnd::GpxDocument;
    ReversalTrack fixture;
    const auto &[a, b, c, d, document, track, first, second] = fixture;
    auto run = [&](RouteProvider::TrackSelection selection, QPointF end, bool destination,
                   QPointF expected, QList<QPointF> stops = {}) {
        RoutePlanner planner;
        planner.setProfile(RouteProvider::aircraftProfile);
        planner.trackFollowingState().setSelection(selection);
        planner.trackFollowingState().approachState().replaceStart(QGeoPositionInfo(QGeoCoordinate(1, 1), QDateTime::currentDateTimeUtc()));
        const auto start = planner.trackFollowingState().approachState().start();
        planner.m_planning.targets.m_destinationSet = destination;
        planner.m_planning.targets.m_end = end;
        planner.m_planning.targets.m_stops = stops;
        planner.m_state = RoutePlanner::Ready;
        planner.reverse();
        QCOMPARE(planner.m_planning.targets.m_end, expected);
        QCOMPARE(planner.m_planning.targets.m_destinationSet, destination);
        QCOMPARE(planner.trackFollowingState().approachState().start(), start);
        QCOMPARE(planner.m_planning.targets.m_stops, stops);
        QTRY_VERIFY(!planner.m_calculationLifecycle.scheduler.m_busy);
    };
    run({document}, d, true, a, {b, c}); // whole track; explicit intermediates
    run({document, 1}, d, true, c);       // selected non-empty segment
    run({document, -1, -1, true}, a, true, d); // reverse back
    run({document}, d, false, d);         // default route destination remains implicit
    track->segments.prepend(std::make_shared<Document::TrkSegment>());
    run({document, 1}, b, true, b);       // Android and osmlin indexes disagree
    track->segments.removeFirst();
    fixture.addRoute();
    run({document, -1, 0}, d, true, d);  // route point preparation excluded
    second->routeSegments.append(std::make_shared<Document::RouteSegment>());
    second->routeTypes.append(std::make_shared<Document::RouteType>());
    run({document, 0}, b, true, b);      // attached route anywhere in file
    second->routeSegments.clear();
    second->routeTypes.clear();
    document->creator = QStringLiteral("OsmAndRouterV2");
    run({document}, d, true, d);         // saved-route preparation excluded
    document->creator = QStringLiteral("cloudmade");
    run({document}, d, true, d);         // Android uses waypoint geometry
    document->creator.clear();

    {
        RoutePlanner empty;
        empty.setProfile(RouteProvider::aircraftProfile);
        empty.trackFollowingState().setSelection({std::make_shared<Document>(), 0, 0, false});
        empty.m_planning.targets.m_destinationSet = true;
        empty.m_planning.targets.m_end = b;
        empty.m_state = RoutePlanner::Ready;
        empty.reverse();
        QCOMPARE(empty.m_planning.targets.m_end, b);
        QTRY_COMPARE(empty.state(), RoutePlanner::Failed);
        QVERIFY(!empty.m_result.m_route.error.isEmpty());
        QCOMPARE(empty.m_planning.targets.m_end, b);
        QVERIFY(empty.trackFollowingState().reverse());
        QTRY_VERIFY(!empty.m_calculationLifecycle.scheduler.m_busy);
    }
}

void TrackTargetTest::reversesOrdinaryTrackWithExplicitStart()
{
    ReversalTrack fixture;
    fixture.addRoute();
    RoutePlanner explicitStart;
    explicitStart.setProfile(RouteProvider::aircraftProfile);
    QVERIFY(explicitStart.followTrack({fixture.document}, QGeoPositionInfo(
        QGeoCoordinate(0, 0.001), QDateTime::currentDateTimeUtc())));
    QTRY_COMPARE(explicitStart.state(), RoutePlanner::Ready);
    QTRY_VERIFY(!explicitStart.m_calculationLifecycle.scheduler.busy());
    explicitStart.trackFollowingState().approachState().checkpoint(321);
    QVERIFY(explicitStart.quickActionPoint(QPointF(0.004, 0.004), 0));
    QCOMPARE(explicitStart.trackFollowingState().approachState().start().coordinate(), QGeoCoordinate(0.004, 0.004));
    QCOMPARE(explicitStart.trackFollowingState().approachState().remaining(), 321.0);
    QTRY_COMPARE(explicitStart.state(), RoutePlanner::Ready);
    QTRY_VERIFY(!explicitStart.m_calculationLifecycle.scheduler.busy());
    QVERIFY(explicitStart.quickActionPoint(fixture.d, 1));
    QTRY_COMPARE(explicitStart.state(), RoutePlanner::Ready);
    QTRY_VERIFY(!explicitStart.m_calculationLifecycle.scheduler.busy());
    const auto explicitPosition = explicitStart.trackFollowingState().approachState().start();
    explicitStart.reverse();
    QCOMPARE(explicitStart.m_planning.targets.m_end, fixture.a);
    QCOMPARE(explicitStart.trackFollowingState().approachState().start(), explicitPosition); // outside 10m of old start
    QTRY_VERIFY(!explicitStart.m_calculationLifecycle.scheduler.busy());
}
