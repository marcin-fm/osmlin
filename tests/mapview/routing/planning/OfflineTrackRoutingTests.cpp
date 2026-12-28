#include <OsmAndCore/QtExtensions.h>

#include "MapViewTest.h"
#include "mapview/routing/TrackTargetTest.h"
#include "mapview/TestSupport.h"
#include "routing/RoutePlanner.h"
#include "routing/RouteProgress.h"

#include <QTcpServer>
#include <QTcpSocket>
#include <QtTest>

#include <OsmAndCore/GpxDocument.h>
#include <utility>

using namespace MapViewTestSupport;

static RouteProvider::Options selectedOnlineProvider()
{
    RouteProvider::Options routeOnlineOptions;
    routeOnlineOptions.onlineRouting = true;
    routeOnlineOptions.onlineProvider = QStringLiteral("osrm");
    routeOnlineOptions.onlineUrl = QStringLiteral("file:///invalid");
    return routeOnlineOptions;
}

void TrackTargetTest::joinsTrackGapOfflineInBothDirections()
{
    const QPointF start(24.159547, 56.92607);
    const QPointF end(24.169659, 56.923128);
    const auto fixture = testMap();
    const auto onlineOptions = selectedOnlineProvider();
    // An ordinary track gap uses the offline router in both directions,
    // even when an online provider is selected for ordinary routes.
    using Document = OsmAnd::GpxDocument;
    auto splitDocument = std::make_shared<Document>();
    auto splitTrack = std::make_shared<Document::Track>();
    for (const auto &point : {start, end}) {
        auto segment = std::make_shared<Document::TrkSegment>();
        auto gapPoint = std::make_shared<Document::WptPt>();
        gapPoint->position = {point.y(), point.x()};
        segment->points.append(gapPoint);
        splitTrack->segments.append(segment);
    }
    splitDocument->tracks.append(splitTrack);
    RouteProvider::TrackApproach wholeTrack;
    wholeTrack.fromBeginning = true;
    RouteProvider::TrackSelection gapSelection{splitDocument};
    for (const bool reverse : {false, true}) {
        gapSelection.reverse = reverse;
        const auto joined = RouteProvider::followTrack(gapSelection, {fixture}, QStringLiteral("car"),
                                                       wholeTrack, onlineOptions);
        QVERIFY2(joined.error.isEmpty(), qPrintable(joined.error));
        QVERIFY2(joined.warning.isEmpty(), qPrintable(joined.warning));
        QVERIFY(joined.points.size() > 2);
        QVERIFY(!joined.roads.isEmpty());
        QCOMPARE(joined.points.first(), reverse ? end : start);
        QCOMPARE(joined.points.last(), reverse ? start : end);
        QCOMPARE(joined.edgeTimes.size(), joined.points.size() - 1);
        for (const auto &step : joined.steps)
            QCOMPARE(joined.points.value(step.pointIndex), step.location);
    }
}

namespace {
using Document = OsmAnd::GpxDocument;

struct OfflineJourney
{
    const QPointF start{24.159547, 56.92607};
    const QPointF end{24.169659, 56.923128};
    const QUrl fixture = testMap();
    const RouteProvider::Route route = RouteProvider::calculate({fixture}, start, end, QStringLiteral("car"));
    QPointF middle;
    QPointF offRoute;
    std::shared_ptr<Document> document = std::make_shared<Document>();
    std::shared_ptr<Document::Route> gpxRoute = std::make_shared<Document::Route>();
    RouteProvider::TrackSelection selection{document};
    RouteProvider::TrackApproach explicitApproach;

    void prepare()
    {
        QVERIFY2(route.error.isEmpty(), qPrintable(route.error));
        QVERIFY(route.distance > 500 && route.distance < 5000);
        QVERIFY(route.duration > 20);
        QVERIFY(route.points.size() > 2);
        QCOMPARE(route.edgeTimes.size(), route.points.size() - 1);
        for (const auto seconds : route.edgeTimes)
            QVERIFY(seconds > 0);
        QVERIFY(QLineF(route.points.first(), start).length() < 0.001);
        QVERIFY(QLineF(route.points.last(), end).length() < 0.001);
        QVERIFY(!route.steps.isEmpty());
        QVERIFY(std::any_of(route.roads.cbegin(), route.roads.cend(), [](const auto &span) {
            return span.ref == QStringLiteral("A6");
        }));
        for (const auto &step : route.steps)
            QCOMPARE(route.points.value(step.pointIndex), step.location);
        middle = route.points.at(route.points.size() / 2);
        for (const auto &coordinate : {start, middle, end}) {
            auto point = std::make_shared<OsmAnd::GpxDocument::WptPt>();
            point->position = {coordinate.y(), coordinate.x()};
            gpxRoute->points.append(point);
        }
        document->routes.append(gpxRoute);
        selection.connectRoutePointsStraight = true;
        explicitApproach.position = {{start.y(), start.x()}, QDateTime::currentDateTimeUtc()};
        offRoute = QPointF(middle.x(), middle.y() + 0.02);
    }
};

static auto observeRouting(auto calculate)
{
    QTcpServer server;
    if (!server.listen(QHostAddress::LocalHost))
        return std::pair{RouteProvider::Route{}, qsizetype(-1)};
    QSignalSpy connections(&server, &QTcpServer::newConnection);
    QObject::connect(&server, &QTcpServer::newConnection, &server, [&server] {
        while (auto *socket = server.nextPendingConnection()) {
            QObject::connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
            const auto respond = [socket] {
                if (!socket->peek(socket->bytesAvailable()).contains("\r\n\r\n"))
                    return;
                socket->readAll();
                socket->write("HTTP/1.1 503 Service Unavailable\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
                socket->disconnectFromHost();
            };
            QObject::connect(socket, &QTcpSocket::readyRead, socket, respond);
            respond();
        }
    });
    RouteProvider::Options options;
    options.onlineRouting = true;
    options.onlineProvider = QStringLiteral("osrm");
    options.onlineVehicle = QStringLiteral("car");
    options.onlineUrl = QStringLiteral("http://127.0.0.1:%1/route/v1/").arg(server.serverPort());
    auto route = calculate(options);
    // The current online path waits for its reply before returning; also
    // allow a queued connection to reach this case's private listener.
    if (connections.isEmpty())
        connections.wait(100);
    return std::pair{std::move(route), connections.size()};
}
} // namespace

void MapViewTest::routesOffline()
{
    OfflineJourney journey;
    journey.prepare();
    if (QTest::currentTestFailed())
        return;
    const auto &fixture = journey.fixture;
    const auto &start = journey.start;
    const auto &middle = journey.middle;
    const auto &end = journey.end;
    const auto &document = journey.document;
    const auto via = RouteProvider::calculate({fixture}, start, end, QStringLiteral("car"), {middle});
    QVERIFY2(via.error.isEmpty(), qPrintable(via.error));
    QCOMPARE(via.stopIndices.size(), 1);
    QVERIFY(via.stopIndices.first() > 0 && via.stopIndices.first() < via.points.size() - 1);
    QVERIFY(QLineF(via.points.at(via.stopIndices.first()), middle).length() < 0.001);
    const auto failedLeg = RouteProvider::calculate(
        {fixture}, start, end, QStringLiteral("car"), {middle, QPointF(24.15, 56.96)});
    QVERIFY(!failedLeg.error.isEmpty());
    QVERIFY(failedLeg.points.isEmpty());
    QVERIFY(failedLeg.stopIndices.isEmpty());
    const auto missing = RouteProvider::calculate({}, start, end, QStringLiteral("car"));
    QVERIFY(!missing.error.isEmpty());
    QVERIFY(missing.points.isEmpty());

    const auto throughGpxRoute = RouteProvider::followTrack({document}, {fixture}, QStringLiteral("car"));
    RouteProvider::TrackSelection routeSelection{document};
    QVERIFY(routeSelection.usesRoutePoints());
    QVERIFY(!routeSelection.hasSavedRoute());
    routeSelection.route = 0;
    QVERIFY(routeSelection.usesRoutePoints());
    routeSelection.route = -1;
    routeSelection.segment = 0;
    QVERIFY(!routeSelection.usesRoutePoints());
    routeSelection.segment = -1;
    QVERIFY2(throughGpxRoute.error.isEmpty(), qPrintable(throughGpxRoute.error));
    QCOMPARE(throughGpxRoute.points, via.points);
    QVERIFY(throughGpxRoute.stopIndices.isEmpty());
    QVERIFY(!RouteProvider::followTrack({document, -1, 1}, {fixture}, QStringLiteral("car")).error.isEmpty());
}

void TrackTargetTest::routesExplicitGpxStops()
{
    OfflineJourney journey;
    journey.prepare();
    if (QTest::currentTestFailed())
        return;
    const auto &selection = journey.selection;
    const auto &fixture = journey.fixture;
    const auto &start = journey.start;
    const auto &middle = journey.middle;
    const auto &end = journey.end;
    const auto &offRoute = journey.offRoute;
    const auto &explicitApproach = journey.explicitApproach;
    const auto direct = RouteProvider::followTrack(selection, {}, QStringLiteral("car"));
    QVERIFY2(direct.error.isEmpty(), qPrintable(direct.error));
    QCOMPARE(direct.points, (QList<QPointF>{start, middle, end}));
    QVERIFY(direct.stopIndices.isEmpty());
    QVERIFY(direct.duration > 0);

    const auto explicitStop = RouteProvider::followTrackWithTargets(
        selection, {}, QStringLiteral("car"), explicitApproach, {}, end, {offRoute});
    QVERIFY2(explicitStop.error.isEmpty(), qPrintable(explicitStop.error));
    QCOMPARE(explicitStop.points, (QList<QPointF>{start, offRoute, end}));
    QCOMPARE(explicitStop.stopIndices, (QList<qsizetype>{1}));
    QVERIFY(!explicitStop.gpx);
    auto roadSelection = selection;
    roadSelection.connectRoutePointsStraight = false;
    const auto aircraft = RouteProvider::followTrackWithTargets(
        roadSelection, {}, RouteProvider::aircraftProfile, explicitApproach, {}, end, {offRoute});
    QCOMPARE(aircraft.points, explicitStop.points);
    QCOMPARE(aircraft.stopIndices, explicitStop.stopIndices);
    const auto roadDefault = RouteProvider::followTrackWithTargets(
        roadSelection, {fixture}, QStringLiteral("car"), explicitApproach, {}, end, {});
    QVERIFY2(roadDefault.error.isEmpty(), qPrintable(roadDefault.error));
    QVERIFY(roadDefault.stopIndices.isEmpty());
    const auto routedStop = RouteProvider::followTrackWithTargets(
        roadSelection, {fixture}, QStringLiteral("car"), explicitApproach, {}, end, {middle});
    QVERIFY2(routedStop.error.isEmpty(), qPrintable(routedStop.error));
    QCOMPARE(routedStop.stopIndices.size(), 1);
    QVERIFY(QLineF(routedStop.points.at(routedStop.stopIndices.first()), middle).length() < 0.001);
    const auto roadDuplicates = RouteProvider::followTrackWithTargets(
        roadSelection, {fixture}, QStringLiteral("car"), explicitApproach, {}, end, {start, start, middle, middle, end});
    QVERIFY2(roadDuplicates.error.isEmpty(), qPrintable(roadDuplicates.error));
    QCOMPARE(roadDuplicates.stopIndices.size(), 5);
    QCOMPARE(roadDuplicates.stopIndices.at(0), qsizetype(0));
    QCOMPARE(roadDuplicates.stopIndices.at(1), qsizetype(0));
    QCOMPARE(roadDuplicates.stopIndices.at(2), roadDuplicates.stopIndices.at(3));
    QCOMPARE(roadDuplicates.stopIndices.at(4), roadDuplicates.points.size() - 1);
    auto reversedExplicitSelection = selection;
    reversedExplicitSelection.reverse = true;
    const auto reversedExplicit = RouteProvider::followTrackWithTargets(
        reversedExplicitSelection, {}, QStringLiteral("car"), explicitApproach, {}, end, {offRoute});
    QCOMPARE(reversedExplicit.points, explicitStop.points);
    QCOMPARE(reversedExplicit.stopIndices, explicitStop.stopIndices);
}

void TrackTargetTest::advancesDuplicateGpxStops()
{
    OfflineJourney journey;
    journey.prepare();
    if (QTest::currentTestFailed())
        return;
    const auto &selection = journey.selection;
    const auto &start = journey.start;
    const auto &offRoute = journey.offRoute;
    const auto &end = journey.end;
    const auto &explicitApproach = journey.explicitApproach;
    const auto direct = RouteProvider::followTrack(selection, {}, QStringLiteral("car"));
    const auto defaultEnd = RouteProvider::followTrackWithTargets(
        selection, {}, QStringLiteral("car"), explicitApproach, {}, end, {});
    QCOMPARE(defaultEnd.points, direct.points);
    QVERIFY(defaultEnd.stopIndices.isEmpty());

    const auto duplicateStops = RouteProvider::followTrackWithTargets(
        selection, {}, QStringLiteral("car"), explicitApproach, {}, end, {start, start, offRoute, offRoute, end});
    QVERIFY2(duplicateStops.error.isEmpty(), qPrintable(duplicateStops.error));
    QCOMPARE(duplicateStops.points, (QList<QPointF>{start, offRoute, end}));
    QCOMPARE(duplicateStops.stopIndices, (QList<qsizetype>{0, 0, 1, 1, 2}));
    QVERIFY(!duplicateStops.gpx);
    RouteProgress duplicateProgress;
    duplicateProgress.reset(duplicateStops, {start, start, offRoute, offRoute, end});
    QCOMPARE(duplicateProgress.advance(explicitApproach.position, duplicateStops, 25).passedStops, qsizetype(2));
    const QGeoPositionInfo offRouteFix({offRoute.y(), offRoute.x()}, QDateTime::currentDateTimeUtc());
    QCOMPARE(duplicateProgress.advance(offRouteFix, duplicateStops, 25).passedStops, qsizetype(4));

    const auto transitFallback = RouteProvider::followTrackWithTargets(
        selection, {}, RouteProvider::transitProfile, explicitApproach, {}, end, {offRoute});
    QVERIFY2(transitFallback.error.isEmpty(), qPrintable(transitFallback.error));
    QCOMPARE(transitFallback.points, direct.points);
    QVERIFY(!transitFallback.points.contains(offRoute));
    const auto noFix = RouteProvider::followTrackWithTargets(
        selection, {}, QStringLiteral("car"), {}, {}, end, {});
    QCOMPARE(noFix.points, direct.points);
    const auto noFixStop = RouteProvider::followTrackWithTargets(
        selection, {}, QStringLiteral("car"), {}, {}, end, {offRoute});
    QVERIFY2(noFixStop.error.isEmpty(), qPrintable(noFixStop.error));
    QCOMPARE(noFixStop.points, direct.points);
    QCOMPARE(noFixStop.stopIndices.size(), 1);
    QVERIFY(!noFixStop.points.contains(offRoute));
}

void TrackTargetTest::resumesReversedGpxRoute()
{
    OfflineJourney journey;
    journey.prepare();
    if (QTest::currentTestFailed())
        return;
    const auto &selection = journey.selection;
    const auto &start = journey.start;
    const auto &middle = journey.middle;
    const auto &end = journey.end;
    const auto &offRoute = journey.offRoute;
    auto reversedSelection = selection;
    reversedSelection.reverse = true;
    RouteProvider::TrackApproach reversedApproach;
    reversedApproach.position = {{end.y(), end.x()}, QDateTime::currentDateTimeUtc()};
    reversedApproach.fromBeginning = true;
    const auto reversedStop = RouteProvider::followTrackWithTargets(
        reversedSelection, {}, QStringLiteral("car"), reversedApproach, {}, start, {offRoute});
    QVERIFY2(reversedStop.error.isEmpty(), qPrintable(reversedStop.error));
    QCOMPARE(reversedStop.points, (QList<QPointF>{end, offRoute, start}));
    QCOMPARE(reversedStop.stopIndices, (QList<qsizetype>{1}));
    QVERIFY(!reversedStop.gpx);

    const auto reversedRouteEnd = RouteProvider::followTrackWithTargets(
        reversedSelection, {}, QStringLiteral("car"), reversedApproach, {}, middle, {});
    QVERIFY2(reversedRouteEnd.error.isEmpty(), qPrintable(reversedRouteEnd.error));
    QCOMPARE(reversedRouteEnd.points, (QList<QPointF>{end, middle, start, middle}));
    QVERIFY(reversedRouteEnd.stopIndices.isEmpty());

    auto progressApproach = reversedApproach;
    progressApproach.previousDistanceToFinish = 0;
    const auto wholeProgress = RouteProvider::followTrackWithTargets(
        selection, {}, QStringLiteral("car"), progressApproach, {}, middle, {});
    QCOMPARE(wholeProgress.points, (QList<QPointF>{end, start, middle, end, middle}));
    const auto overrideWholeProgress = RouteProvider::followTrackWithTargets(
        selection, {}, QStringLiteral("car"), progressApproach, {}, middle, {offRoute});
    QVERIFY2(overrideWholeProgress.error.isEmpty(), qPrintable(overrideWholeProgress.error));
    QCOMPARE(overrideWholeProgress.points, (QList<QPointF>{end, offRoute, middle}));
    QCOMPARE(overrideWholeProgress.stopIndices, (QList<qsizetype>{1}));
    progressApproach.fromBeginning = false;
    const auto remainingProgress = RouteProvider::followTrackWithTargets(
        selection, {}, QStringLiteral("car"), progressApproach, {}, middle, {});
    QVERIFY2(remainingProgress.error.isEmpty(), qPrintable(remainingProgress.error));
    QVERIFY(!remainingProgress.points.contains(start));
    const auto overrideProgress = RouteProvider::followTrackWithTargets(
        selection, {}, QStringLiteral("car"), progressApproach, {}, middle, {offRoute});
    QCOMPARE(overrideProgress.points, (QList<QPointF>{end, offRoute, middle}));
    QCOMPARE(overrideProgress.stopIndices, (QList<qsizetype>{1}));
}

void TrackTargetTest::replacesForwardEndpointAndRejectsInvalidStops()
{
    OfflineJourney journey;
    journey.prepare();
    if (QTest::currentTestFailed())
        return;
    const auto &selection = journey.selection;
    const auto &start = journey.start;
    const auto &middle = journey.middle;
    const auto &end = journey.end;
    const auto &offRoute = journey.offRoute;
    const auto &explicitApproach = journey.explicitApproach;
    const auto &document = journey.document;
    const auto changedRouteEnd = RouteProvider::followTrackWithTargets(
        selection, {}, QStringLiteral("car"), explicitApproach, {}, middle, {});
    QVERIFY2(changedRouteEnd.error.isEmpty(), qPrintable(changedRouteEnd.error));
    QCOMPARE(changedRouteEnd.points, (QList<QPointF>{start, middle, end, middle}));
    QVERIFY(changedRouteEnd.stopIndices.isEmpty());

    const auto invalidStops = RouteProvider::followTrackWithTargets(
        {document, -1, 1}, {}, QStringLiteral("car"), explicitApproach, {}, end, {offRoute});
    QVERIFY(!invalidStops.error.isEmpty());
}

void TrackTargetTest::keepsGpxStopsOffline()
{
    OfflineJourney journey;
    journey.prepare();
    if (QTest::currentTestFailed())
        return;
    const auto &selection = journey.selection;
    const auto &start = journey.start;
    const auto &middle = journey.middle;
    const auto &end = journey.end;
    const auto &offRoute = journey.offRoute;
    const auto &explicitApproach = journey.explicitApproach;
    const auto &fixture = journey.fixture;
    auto routedSelection = selection;
    routedSelection.connectRoutePointsStraight = false;
    const auto routeOnlineOptions = selectedOnlineProvider();
    const auto routedStops = RouteProvider::followTrackWithTargets(
        routedSelection, {fixture}, QStringLiteral("car"), explicitApproach, routeOnlineOptions,
        end, {start, start, middle, middle, end});
    QVERIFY2(routedStops.error.isEmpty(), qPrintable(routedStops.error));
    QCOMPARE(routedStops.stopIndices.size(), 5);
    QCOMPARE(routedStops.stopIndices.at(0), qsizetype(0));
    QCOMPARE(routedStops.stopIndices.at(1), qsizetype(0));
    QCOMPARE(routedStops.stopIndices.at(2), routedStops.stopIndices.at(3));
    QVERIFY(QLineF(routedStops.points.at(routedStops.stopIndices.at(2)), middle).length() < 0.001);
    QCOMPARE(routedStops.stopIndices.at(4), routedStops.points.size() - 1);
    const auto missingRoads = RouteProvider::followTrackWithTargets(
        routedSelection, {}, QStringLiteral("car"), explicitApproach, routeOnlineOptions, end, {offRoute});
    QVERIFY(!missingRoads.error.isEmpty());
    QVERIFY(missingRoads.points.isEmpty());
    QVERIFY(missingRoads.stopIndices.isEmpty());

    const auto [offlineRouteMode, routeModeConnections] = observeRouting([&](const auto &options) {
        return RouteProvider::followTrackWithTargets(
            routedSelection, {fixture}, QStringLiteral("car"), explicitApproach, options, end, {middle});
    });
    QCOMPARE(routeModeConnections, 0);
    QVERIFY2(offlineRouteMode.error.isEmpty(), qPrintable(offlineRouteMode.error));
    QCOMPARE(offlineRouteMode.stopIndices.size(), 1);
    const auto offlineStopIndex = offlineRouteMode.stopIndices.constFirst();
    QVERIFY(offlineStopIndex >= 0 && offlineStopIndex < offlineRouteMode.points.size());
    QVERIFY(QLineF(offlineRouteMode.points.at(offlineStopIndex), middle).length() < 0.001);
}

void TrackTargetTest::retainsPreviousGpxTargetsOnFailure()
{
    OfflineJourney journey;
    journey.prepare();
    if (QTest::currentTestFailed())
        return;
    const auto &selection = journey.selection;
    const auto &start = journey.start;
    const auto &middle = journey.middle;
    const auto &end = journey.end;
    const auto &offRoute = journey.offRoute;
    const auto &explicitApproach = journey.explicitApproach;
    const auto &document = journey.document;
    RoutePlanner targetPlanner;
    targetPlanner.setProfile(RouteProvider::aircraftProfile);
    QVERIFY(targetPlanner.followTrack(selection, explicitApproach.position));
    QTRY_COMPARE(targetPlanner.state(), RoutePlanner::Ready);
    QVERIFY(targetPlanner.quickActionPoint(offRoute, 3));
    QTRY_COMPARE(targetPlanner.state(), RoutePlanner::Ready);
    QCOMPARE(targetPlanner.points(), (QList<QPointF>{start, offRoute, end}));
    QCOMPARE(targetPlanner.m_result.m_route.stopIndices, (QList<qsizetype>{1}));
    QVERIFY(targetPlanner.quickActionPoint(middle, 1));
    QTRY_COMPARE(targetPlanner.state(), RoutePlanner::Ready);
    QCOMPARE(targetPlanner.points(), (QList<QPointF>{start, offRoute, middle}));
    QSignalSpy selectionChanged(&targetPlanner, &RoutePlanner::trackSelectionChanged);
    QVERIFY(!targetPlanner.followTrack({document, -1, 1}, explicitApproach.position));
    QCOMPARE(selectionChanged.size(), 0);
    QCOMPARE(targetPlanner.state(), RoutePlanner::Ready);
    QCOMPARE(targetPlanner.trackSelection().document.get(), selection.document.get());
    QCOMPARE(targetPlanner.trackSelection().segment, selection.segment);
    QCOMPARE(targetPlanner.trackSelection().route, selection.route);
    QCOMPARE(targetPlanner.points(), (QList<QPointF>{start, offRoute, middle}));
    QCOMPARE(targetPlanner.m_result.m_route.stopIndices, (QList<qsizetype>{1}));
}

static RouteProvider::TrackSelection shortRouteSelection(const OfflineJourney &journey)
{
    const auto &gpxRoute = journey.gpxRoute;
    auto shortDocument = std::make_shared<OsmAnd::GpxDocument>();
    auto shortRoute = std::make_shared<OsmAnd::GpxDocument::Route>();
    shortRoute->points = {gpxRoute->points.at(0), gpxRoute->points.at(1)};
    shortDocument->routes.append(shortRoute);
    RouteProvider::TrackSelection shortSelection{shortDocument};
    shortSelection.connectRoutePointsStraight = true;
    return shortSelection;
}

void TrackTargetTest::connectsGpxRouteEndpointOffline()
{
    OfflineJourney journey;
    journey.prepare();
    if (QTest::currentTestFailed())
        return;
    const auto &fixture = journey.fixture;
    const auto &end = journey.end;
    const auto shortSelection = shortRouteSelection(journey);
    RouteProvider::TrackApproach roadApproach;
    roadApproach.routeConnections = true;
    const auto onlineOptions = selectedOnlineProvider();
    const auto [offlineConnector, routeConnectorConnections] = observeRouting([&](const auto &options) {
        return RouteProvider::followTrackWithTargets(
            shortSelection, {fixture}, QStringLiteral("car"), roadApproach, options, end, {});
    });
    QCOMPARE(routeConnectorConnections, 0);
    QVERIFY2(offlineConnector.error.isEmpty(), qPrintable(offlineConnector.error));
    QVERIFY2(offlineConnector.warning.isEmpty(), qPrintable(offlineConnector.warning));
    const auto connectorEnd = offlineConnector.points.last();
    const double endpointError = QGeoCoordinate(connectorEnd.y(), connectorEnd.x())
                                     .distanceTo(QGeoCoordinate(end.y(), end.x()));
    qInfo().noquote() << QStringLiteral("Offline GPX connector endpoint: %1,%2; requested %3,%4; error %5 m")
                             .arg(connectorEnd.x(), 0, 'g', 17).arg(connectorEnd.y(), 0, 'g', 17)
                             .arg(end.x(), 0, 'g', 17).arg(end.y(), 0, 'g', 17)
                             .arg(endpointError, 0, 'g', 17);
    QVERIFY(endpointError < 1.0);
    const auto fallbackConnector = RouteProvider::followTrackWithTargets(
        shortSelection, {}, QStringLiteral("car"), roadApproach, onlineOptions, end, {});
    QVERIFY(fallbackConnector.error.isEmpty());
    QVERIFY(!fallbackConnector.warning.isEmpty());
    QCOMPARE(fallbackConnector.points.last(), end);
}

void TrackTargetTest::checksFinalConnectorThreshold()
{
    OfflineJourney journey;
    journey.prepare();
    if (QTest::currentTestFailed())
        return;
    const auto &middle = journey.middle;
    const auto shortSelection = shortRouteSelection(journey);
    RouteProvider::TrackApproach roadApproach;
    roadApproach.routeConnections = true;
    // Both sides of the GPX final connector threshold, with and without routing.
    const QPointF nearTarget(middle.x() + 0.0004, middle.y());
    const QPointF farTarget(middle.x() + 0.0012, middle.y());
    QVERIFY(QGeoCoordinate(middle.y(), middle.x()).distanceTo(
                QGeoCoordinate(nearTarget.y(), nearTarget.x())) < 60);
    QVERIFY(QGeoCoordinate(middle.y(), middle.x()).distanceTo(
                QGeoCoordinate(farTarget.y(), farTarget.x())) > 60);
    const auto nearFinal = RouteProvider::followTrackWithTargets(
        shortSelection, {}, QStringLiteral("car"), roadApproach, {}, nearTarget, {});
    QVERIFY2(nearFinal.error.isEmpty(), qPrintable(nearFinal.error));
    QVERIFY(nearFinal.warning.isEmpty());
    QCOMPARE(nearFinal.points.last(), middle);
    const auto farFinal = RouteProvider::followTrackWithTargets(
        shortSelection, {}, QStringLiteral("car"), roadApproach, {}, farTarget, {});
    QVERIFY2(farFinal.error.isEmpty(), qPrintable(farFinal.error));
    QVERIFY(!farFinal.warning.isEmpty());
    QCOMPARE(farFinal.points.last(), farTarget);
    roadApproach.routeConnections = false;
    const auto straightFinal = RouteProvider::followTrackWithTargets(
        shortSelection, {}, QStringLiteral("car"), roadApproach, {}, farTarget, {});
    QVERIFY2(straightFinal.error.isEmpty(), qPrintable(straightFinal.error));
    QVERIFY(straightFinal.warning.isEmpty());
    QCOMPARE(straightFinal.points.last(), farTarget);
}

void TrackTargetTest::connectsGpxTrackEndpointsOffline()
{
    OfflineJourney journey;
    journey.prepare();
    if (QTest::currentTestFailed())
        return;
    const auto &gpxRoute = journey.gpxRoute;
    const auto &fixture = journey.fixture;
    const auto &start = journey.start;
    const auto &middle = journey.middle;
    const auto &end = journey.end;
    RouteProvider::TrackApproach roadApproach;
    roadApproach.routeConnections = true;
    auto shortTrackDocument = std::make_shared<Document>();
    auto shortTrack = std::make_shared<Document::Track>();
    auto shortSegment = std::make_shared<Document::TrkSegment>();
    shortSegment->points = {gpxRoute->points.at(0), gpxRoute->points.at(1)};
    shortTrack->segments.append(shortSegment);
    shortTrackDocument->tracks.append(shortTrack);
    RouteProvider::TrackSelection shortTrackSelection{shortTrackDocument};
    shortTrackSelection.connectRoutePointsStraight = true;
    const auto [offlineTrackConnector, trackConnectorConnections] = observeRouting([&](const auto &options) {
        return RouteProvider::followTrackWithTargets(
            shortTrackSelection, {fixture}, QStringLiteral("car"), roadApproach, options, end, {});
    });
    QCOMPARE(trackConnectorConnections, 0);
    QVERIFY2(offlineTrackConnector.error.isEmpty(), qPrintable(offlineTrackConnector.error));
    QVERIFY2(offlineTrackConnector.warning.isEmpty(), qPrintable(offlineTrackConnector.warning));
    const auto trackConnectorEnd = offlineTrackConnector.points.last();
    const double trackEndpointError = QGeoCoordinate(trackConnectorEnd.y(), trackConnectorEnd.x())
                                          .distanceTo(QGeoCoordinate(end.y(), end.x()));
    QVERIFY(trackEndpointError < 1.0);
    const auto [fallbackTrackConnector, fallbackConnections] = observeRouting([&](const auto &options) {
        return RouteProvider::followTrackWithTargets(
            shortTrackSelection, {}, QStringLiteral("car"), roadApproach, options, end, {});
    });
    QCOMPARE(fallbackConnections, 0);
    QVERIFY(fallbackTrackConnector.error.isEmpty());
    QVERIFY(!fallbackTrackConnector.warning.isEmpty());
    QCOMPARE(fallbackTrackConnector.points.last(), end);
    // Force the entire track to isolate the initial connector threshold.
    RouteProvider::TrackApproach initial;
    initial.fromBeginning = true;
    initial.position = {QGeoCoordinate(start.y(), start.x() - 0.0004), QDateTime::currentDateTimeUtc()};
    const auto nearStart = RouteProvider::followTrack(shortTrackSelection, {}, QStringLiteral("car"), initial);
    QVERIFY2(nearStart.error.isEmpty(), qPrintable(nearStart.error));
    QVERIFY(nearStart.warning.isEmpty());
    QCOMPARE(nearStart.points.first(), start);
    const QPointF farStart(start.x() - 0.0012, start.y());
    initial.position = {QGeoCoordinate(farStart.y(), farStart.x()), QDateTime::currentDateTimeUtc()};
    const auto failedStart = RouteProvider::followTrack(shortTrackSelection, {}, QStringLiteral("car"), initial);
    QVERIFY2(failedStart.error.isEmpty(), qPrintable(failedStart.error));
    QVERIFY(!failedStart.warning.isEmpty());
    QCOMPARE(failedStart.points.first(), farStart);
    initial.routeConnections = false;
    const auto straightStart = RouteProvider::followTrack(shortTrackSelection, {}, QStringLiteral("car"), initial);
    QVERIFY2(straightStart.error.isEmpty(), qPrintable(straightStart.error));
    QVERIFY(straightStart.warning.isEmpty());
    QCOMPARE(straightStart.points.first(), farStart);
}

void TrackTargetTest::changesGpxEndpointAndDirection()
{
    OfflineJourney journey;
    journey.prepare();
    if (QTest::currentTestFailed())
        return;
    const auto &gpxRoute = journey.gpxRoute;
    const auto &start = journey.start;
    const auto &middle = journey.middle;
    const auto &end = journey.end;
    auto selection = journey.selection;
    const auto direct = RouteProvider::followTrack(selection, {}, QStringLiteral("car"));
    const QPointF changedEnd(end.x() + 0.02, end.y());
    const auto changed = RouteProvider::followTrackWithTargets(selection, {}, QStringLiteral("car"),
        {}, {}, changedEnd, {middle});
    QVERIFY2(changed.error.isEmpty(), qPrintable(changed.error));
    QCOMPARE(changed.points.last(), changedEnd);
    QCOMPARE(changed.stopIndices.size(), 1);
    QCOMPARE(changed.points.at(changed.stopIndices.first()), middle);
    QCOMPARE(changed.edgeTimes.size(), changed.points.size() - 1);
    QVERIFY(changed.distance > direct.distance);
    const auto truncated = RouteProvider::followTrackWithTargets(selection, {}, QStringLiteral("car"),
        {}, {}, middle, {});
    QCOMPARE(truncated.points.last(), middle);
    QVERIFY(truncated.distance < direct.distance);
    auto ordinaryDocument = std::make_shared<OsmAnd::GpxDocument>();
    auto ordinaryTrack = std::make_shared<OsmAnd::GpxDocument::Track>();
    auto ordinarySegment = std::make_shared<OsmAnd::GpxDocument::TrkSegment>();
    ordinarySegment->points = gpxRoute->points;
    ordinaryTrack->segments.append(ordinarySegment);
    ordinaryDocument->tracks.append(ordinaryTrack);
    RouteProvider::TrackSelection ordinarySelection{ordinaryDocument};
    const auto changedTrack = RouteProvider::followTrackWithTargets(
        ordinarySelection, {}, QStringLiteral("car"), {}, {}, changedEnd, {middle});
    QVERIFY2(changedTrack.error.isEmpty(), qPrintable(changedTrack.error));
    QCOMPARE(changedTrack.points.last(), changedEnd);
    QCOMPARE(changedTrack.stopIndices.size(), 1);
    QCOMPARE(changedTrack.points.at(changedTrack.stopIndices.first()), middle);
    QCOMPARE(changedTrack.edgeTimes.size(), changedTrack.points.size() - 1);
    QVERIFY(changedTrack.distance > direct.distance);
    const auto truncatedTrack = RouteProvider::followTrackWithTargets(
        ordinarySelection, {}, QStringLiteral("car"), {}, {}, middle, {});
    QCOMPARE(truncatedTrack.points.last(), middle);
    QVERIFY(truncatedTrack.distance < direct.distance);
    selection.reverse = true;
    const auto reversed = RouteProvider::followTrack(selection, {}, QStringLiteral("car"));
    QCOMPARE(reversed.points, (QList<QPointF>{end, middle, start}));
    selection.connectRoutePointsStraight = false;
    QVERIFY(!RouteProvider::followTrack(selection, {}, QStringLiteral("car")).error.isEmpty());
}

static void prepareSavedRoute(const std::shared_ptr<Document::Route> &gpxRoute,
                              RouteProvider::TrackSelection &reversedAttached)
{
    auto attached = std::make_shared<OsmAnd::GpxDocument>();
    attached->creator = QStringLiteral("OsmAndRouterV2");
    attached->routes.append(gpxRoute);
    auto track = std::make_shared<OsmAnd::GpxDocument::Track>();
    auto segment = std::make_shared<OsmAnd::GpxDocument::TrkSegment>();
    segment->points = gpxRoute->points;
    auto saved = std::make_shared<OsmAnd::GpxDocument::RouteSegment>();
    saved->startTrackPointIndex = QStringLiteral("0");
    saved->length = QStringLiteral("3");
    segment->routeSegments.append(saved);
    track->segments.append(segment);
    attached->tracks.append(track);
    reversedAttached = RouteProvider::TrackSelection{attached};
    QVERIFY(reversedAttached.hasSavedRoute());
    reversedAttached.segment = 1;
    QVERIFY(!reversedAttached.hasSavedRoute());
    reversedAttached.segment = 0;
    QVERIFY(reversedAttached.hasSavedRoute());
    reversedAttached.segment = -1;
    segment->points.append(std::make_shared<OsmAnd::GpxDocument::WptPt>());
    QVERIFY(!reversedAttached.usesRoutePoints());
    segment->points = gpxRoute->points;
}

static void verifyReverseBypassesOnlineProvider(const OfflineJourney &journey,
                                                const RouteProvider::TrackSelection &reversedAttached,
                                                const RouteProvider::Route &recalculated)
{
    const auto &fixture = journey.fixture;
    const auto &start = journey.start;
    const auto &middle = journey.middle;
    const auto &end = journey.end;
    // The ordinary equivalent must contact its own loopback provider.
    const auto [normalOnline, controlConnections] = observeRouting([&](const auto &options) {
        return RouteProvider::calculate({fixture}, end, start, QStringLiteral("car"), {middle}, options);
    });
    QCOMPARE(controlConnections, 1);
    QVERIFY(!normalOnline.error.isEmpty());
    const auto [recalculatedOffline, reverseConnections] = observeRouting([&](const auto &options) {
        return RouteProvider::followTrack(reversedAttached, {fixture}, QStringLiteral("car"), {}, options);
    });
    QCOMPARE(reverseConnections, 0);
    QVERIFY2(recalculatedOffline.error.isEmpty(), qPrintable(recalculatedOffline.error));
    QCOMPARE(recalculatedOffline.points, recalculated.points);
    QVERIFY(recalculatedOffline.stopIndices.isEmpty());
}

void TrackTargetTest::recalculatesReversedSavedRoute()
{
    OfflineJourney journey;
    journey.prepare();
    if (QTest::currentTestFailed())
        return;
    RouteProvider::TrackSelection reversedAttached{};
    prepareSavedRoute(journey.gpxRoute, reversedAttached);
    if (QTest::currentTestFailed())
        return;
    const auto &fixture = journey.fixture;
    const auto &start = journey.start;
    const auto &middle = journey.middle;
    const auto &end = journey.end;
    const auto onlineOptions = selectedOnlineProvider();
    reversedAttached.reverse = true;
    const auto recalculated = RouteProvider::followTrack(reversedAttached, {fixture}, QStringLiteral("car"));
    QVERIFY2(recalculated.error.isEmpty(), qPrintable(recalculated.error));
    QVERIFY(recalculated.stopIndices.isEmpty());
    QVERIFY(QLineF(recalculated.points.first(), end).length() < 0.001);
    QVERIFY(QLineF(recalculated.points.last(), start).length() < 0.001);
    verifyReverseBypassesOnlineProvider(journey, reversedAttached, recalculated);
    if (QTest::currentTestFailed())
        return;
    const auto missingOffline = RouteProvider::followTrack(
        reversedAttached, {}, QStringLiteral("car"), {}, onlineOptions);
    QVERIFY(!missingOffline.error.isEmpty());
    // Reversing saved route points with an unavailable plug-in must stay offline.
    const auto unavailableProfile = RouteProvider::followTrack(
        reversedAttached, {fixture}, QStringLiteral("missing-plugin-router"), {}, onlineOptions);
    QCOMPARE(unavailableProfile.error, QStringLiteral("The selected routing profile is unavailable."));
    QVERIFY(unavailableProfile.points.isEmpty());
    QVERIFY(unavailableProfile.stopIndices.isEmpty());
    const auto straightAircraft = RouteProvider::followTrack(
        reversedAttached, {}, QStringLiteral("aircraft"), {}, onlineOptions);
    QVERIFY2(straightAircraft.error.isEmpty(), qPrintable(straightAircraft.error));
    QCOMPARE(straightAircraft.points, (QList<QPointF>{end, middle, start}));
    RouteProvider::TrackApproach approach;
    const auto nearEnd = recalculated.points.at(recalculated.points.size() - 3);
    approach.position = {{nearEnd.y(), nearEnd.x()}, QDateTime::currentDateTimeUtc()};
    approach.routeConnections = false;
    const auto joined = RouteProvider::followTrack(reversedAttached, {fixture}, QStringLiteral("car"), approach);
    QVERIFY2(joined.error.isEmpty(), qPrintable(joined.error));
    QVERIFY(joined.points.size() < recalculated.points.size());
    QCOMPARE(joined.edgeTimes.size(), joined.points.size() - 1);
    QVERIFY(joined.distance < recalculated.distance);
    QCOMPARE(joined.points.constLast(), recalculated.points.constLast());
    for (const auto &step : joined.steps)
        QCOMPARE(joined.points.value(step.pointIndex), step.location);
    QVERIFY(!RouteProvider::followTrack(reversedAttached, {}, QStringLiteral("car")).error.isEmpty());
    reversedAttached.recalculateReverseRoute = false;
    const auto original = RouteProvider::followTrack(reversedAttached, {}, QStringLiteral("car"));
    QVERIFY2(original.error.isEmpty(), qPrintable(original.error));
    QCOMPARE(original.points, (QList<QPointF>{end, middle, start}));
    RouteProvider::TrackApproach reverseApproach;
    reverseApproach.position = {{end.y(), end.x()}, QDateTime::currentDateTimeUtc()};
    reverseApproach.fromBeginning = true;
    const auto savedWithStop = RouteProvider::followTrackWithTargets(
        reversedAttached, {}, QStringLiteral("car"), reverseApproach, {}, start, {middle});
    QVERIFY2(savedWithStop.error.isEmpty(), qPrintable(savedWithStop.error));
    QCOMPARE(savedWithStop.points, original.points);
    QCOMPARE(savedWithStop.stopIndices, (QList<qsizetype>{1}));
    reversedAttached.recalculateReverseRoute = true;
    const auto savedRecalculated = RouteProvider::followTrackWithTargets(
        reversedAttached, {fixture}, QStringLiteral("car"), reverseApproach, {}, start, {middle});
    QVERIFY2(savedRecalculated.error.isEmpty(), qPrintable(savedRecalculated.error));
    QCOMPARE(savedRecalculated.stopIndices.size(), 1);
    QVERIFY(QLineF(savedRecalculated.points.at(savedRecalculated.stopIndices.first()), middle).length() < 0.001);
}

void MapViewTest::resumesLoopRouteWithOrderedTrackTargets()
{
    auto loopDocument = std::make_shared<OsmAnd::GpxDocument>();
    auto loopRoute = std::make_shared<OsmAnd::GpxDocument::Route>();
    for (const QPointF point : {QPointF(0, 0), QPointF(0.001, 0), QPointF(0.002, 0),
                                QPointF(0.003, 0), QPointF(0.00105, 0), QPointF(0.004, 0)}) {
        auto entry = std::make_shared<OsmAnd::GpxDocument::WptPt>();
        entry->position = {point.y(), point.x()};
        loopRoute->points.append(entry);
    }
    loopDocument->routes.append(loopRoute);
    RouteProvider::TrackSelection loopSelection{loopDocument};
    loopSelection.connectRoutePointsStraight = true;
    const auto loop = RouteProvider::followTrackWithTargets(
        loopSelection, {}, QStringLiteral("car"), {}, {}, {0.004, 0}, {{0.00105, 0}, {0.003, 0}});
    QVERIFY2(loop.error.isEmpty(), qPrintable(loop.error));
    QCOMPARE(loop.stopIndices, (QList<qsizetype>{1, 3}));
    auto loopTrackDocument = std::make_shared<OsmAnd::GpxDocument>();
    auto loopTrack = std::make_shared<OsmAnd::GpxDocument::Track>();
    auto loopSegment = std::make_shared<OsmAnd::GpxDocument::TrkSegment>();
    loopSegment->points = loopRoute->points;
    loopTrack->segments.append(loopSegment);
    loopTrackDocument->tracks.append(loopTrack);
    RouteProvider::TrackSelection loopTrackSelection{loopTrackDocument};
    loopTrackSelection.connectRoutePointsStraight = true;
    const auto trackLoop = RouteProvider::followTrackWithTargets(
        loopTrackSelection, {}, QStringLiteral("car"), {}, {}, {0.004, 0}, {{0.00105, 0}, {0.003, 0}});
    QVERIFY2(trackLoop.error.isEmpty(), qPrintable(trackLoop.error));
    QCOMPARE(trackLoop.stopIndices, (QList<qsizetype>{1, 3}));
    RouteProvider::TrackApproach routeResume;
    routeResume.position = {{0, 0.003}, QDateTime::currentDateTimeUtc()};
    routeResume.previousDistanceToFinish = 100;
    routeResume.fromBeginning = true;
    const auto fullRoutePoints = RouteProvider::followTrack(loopSelection, {}, QStringLiteral("car"), routeResume);
    QVERIFY2(fullRoutePoints.error.isEmpty(), qPrintable(fullRoutePoints.error));
    QCOMPARE(fullRoutePoints.points, (QList<QPointF>{{0.003, 0}, {0, 0}, {0.001, 0}, {0.002, 0},
                                                    {0.003, 0}, {0.00105, 0}, {0.004, 0}}));
    QVERIFY(fullRoutePoints.stopIndices.isEmpty());

    routeResume.fromBeginning = false;
    const auto remainingRoutePoints = RouteProvider::followTrack(loopSelection, {}, QStringLiteral("car"), routeResume);
    QVERIFY2(remainingRoutePoints.error.isEmpty(), qPrintable(remainingRoutePoints.error));
    QVERIFY(!remainingRoutePoints.points.contains(QPointF(0, 0)));
    QCOMPARE(remainingRoutePoints.points.last(), QPointF(0.004, 0));
    QVERIFY(remainingRoutePoints.stopIndices.isEmpty());
}
