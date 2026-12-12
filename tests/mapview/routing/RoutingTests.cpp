#include <OsmAndCore/QtExtensions.h>

#include "MapViewTest.h"
#include "mapview/TestSupport.h"
#include "map/MapView.h"
#include "settings/ApplicationProfiles.h"
#include "desktop/GeoLink.h"
#include "routing/RouteProvider.h"
#include "routing/RouteProgress.h"
#include "search/SearchHistory.h"
#include "search/MapSearch.h"

#include <QDir>
#include <QFile>
#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QScopeGuard>
#include <QSettings>
#include <QTemporaryDir>
#include <QAccessible>
#include <QTcpServer>
#include <QTcpSocket>
#include <QtTest>

#include <OsmAndCore/GpxDocument.h>
#include <cmath>
#include <utility>

using namespace MapViewTestSupport;

void MapViewTest::associatesIntermediateDirections()
{
    RouteProvider::Route route;
    route.points = {{0, 0}, {0.001, 0}, {0.002, 0}, {0.003, 0},
                    {0.004, 0}, {0.005, 0}, {0.006, 0}};
    route.steps = {{route.points.at(0), QStringLiteral("Start"), 0, 0, QStringLiteral("C")},
                   {route.points.at(2), QStringLiteral("Left"), 0, 2, QStringLiteral("TL")},
                   {route.points.at(5), QStringLiteral("Right"), 0, 5, QStringLiteral("TR")}};
    route.stopIndices = {1, 3, 4};
    // The first stop is within 50 m of the turn, despite a different point index.
    const QList<QPointF> stops{{0.0017, 0}, {0.003, 0}, {0.0047, 0}};
    const auto associated = RouteProvider::associateIntermediateDirections(route, stops);
    QVERIFY(associated.has_value());
    QCOMPARE(associated->stopDirections, (QList<qsizetype>{1, 2, 3}));
    QCOMPARE(associated->directions.size(), 4);
    QCOMPARE(associated->directions.at(1).turn, QStringLiteral("TL"));
    QCOMPARE(associated->directions.at(2).turn, QStringLiteral("C"));
    QCOMPARE(associated->directions.at(2).pointIndex, 3);
    QCOMPARE(associated->directions.at(3).turn, QStringLiteral("TR"));
    QCOMPARE(route.steps.size(), 3);
    QCOMPARE(route.stopIndices, (QList<qsizetype>{1, 3, 4}));

    // Test the threshold independently of geodesic floating point roundoff.
    QVERIFY(!RouteProvider::shouldSplitIntermediateDirection(2, 1, 50.0));
    QVERIFY(RouteProvider::shouldSplitIntermediateDirection(2, 1, 50.001));
    QVERIFY(!RouteProvider::shouldSplitIntermediateDirection(1, 1, 100.0));
    const QGeoCoordinate turn(0, 0.002);
    const auto atThreshold = turn.atDistanceAndAzimuth(50, 270);
    route.stopIndices = {1};
    const auto threshold = RouteProvider::associateIntermediateDirections(
        route, {{atThreshold.longitude(), atThreshold.latitude()}});
    QVERIFY(threshold.has_value());
    QVERIFY(threshold->directions.at(threshold->stopDirections.first()).pointIndex >= 1);
    const auto beyond = turn.atDistanceAndAzimuth(50.1, 270);
    const auto split = RouteProvider::associateIntermediateDirections(route, {{beyond.longitude(), beyond.latitude()}});
    QVERIFY(split.has_value());
    QCOMPARE(split->directions.at(split->stopDirections.first()).pointIndex, 1);
    QCOMPARE(split->directions.at(split->stopDirections.first()).turn, QStringLiteral("C"));

    route.stopIndices = {5, 6};
    const auto trailing = RouteProvider::associateIntermediateDirections(route, {route.points.at(5), route.points.at(6)});
    QVERIFY(trailing.has_value());
    QCOMPARE(trailing->stopDirections, (QList<qsizetype>{2, 3}));
    QCOMPARE(trailing->directions.at(3).pointIndex, 6);
    route.stopIndices = {4, 3};
    QVERIFY(!RouteProvider::associateIntermediateDirections(route, {route.points.at(4), route.points.at(3)}));
    QVERIFY(!RouteProvider::associateIntermediateDirections(route, {route.points.at(4)}));

    // Both stops are within 50 m of the same last turn: retain distinct,
    // ordered associations instead of appending the second behind the turn.
    RouteProvider::Route shared;
    shared.points = {{0, 0}, {0.0007, 0}, {0.0008, 0}, {0.001, 0}, {0.002, 0}};
    shared.steps = {{shared.points.at(3), QStringLiteral("Left"), 0, 3, QStringLiteral("TL")}};
    shared.stopIndices = {1, 2};
    const auto close = RouteProvider::associateIntermediateDirections(shared, {shared.points.at(1), shared.points.at(2)});
    QVERIFY(close);
    QCOMPARE(close->stopDirections, (QList<qsizetype>{0, 1}));
    QCOMPARE(close->directions.at(0).pointIndex, 1);
    QCOMPARE(close->directions.at(1).pointIndex, 3);
    shared.stopIndices = {1, 1};
    const auto coincident = RouteProvider::associateIntermediateDirections(shared, {shared.points.at(1), shared.points.at(1)});
    QVERIFY(coincident);
    QCOMPARE(coincident->stopDirections, (QList<qsizetype>{0, 1}));
    QCOMPARE(coincident->directions.at(0).pointIndex, 1);
    QCOMPARE(coincident->directions.at(1).pointIndex, 3);
    shared.stopIndices = {3, 3};
    const auto atTurn = RouteProvider::associateIntermediateDirections(shared, {shared.points.at(3), shared.points.at(3)});
    QVERIFY(atTurn);
    QCOMPARE(atTurn->stopDirections, (QList<qsizetype>{0, 1}));
    QCOMPARE(atTurn->directions.at(0).pointIndex, 3);
    QCOMPARE(atTurn->directions.at(1).pointIndex, 3);
    for (const auto *result : {&*close, &*coincident, &*atTurn}) {
        for (qsizetype i = 1; i < result->directions.size(); ++i)
            QVERIFY(result->directions.at(i - 1).pointIndex <= result->directions.at(i).pointIndex);
    }
}

void MapViewTest::routesOffline()
{
    const QPointF start(24.159547, 56.92607);
    const QPointF end(24.169659, 56.923128);
    const auto fixture = QUrl::fromLocalFile(QStringLiteral(OSMLIN_TEST_MAP));
    const auto route = RouteProvider::calculate({fixture}, start, end, QStringLiteral("car"));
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
    const auto middle = route.points.at(route.points.size() / 2);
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

    auto document = std::make_shared<OsmAnd::GpxDocument>();
    auto gpxRoute = std::make_shared<OsmAnd::GpxDocument::Route>();
    for (const auto &coordinate : {start, middle, end}) {
        auto point = std::make_shared<OsmAnd::GpxDocument::WptPt>();
        point->position = {coordinate.y(), coordinate.x()};
        gpxRoute->points.append(point);
    }
    document->routes.append(gpxRoute);
    const auto throughGpxRoute = RouteProvider::followTrack({document}, {fixture}, QStringLiteral("car"));
    QVERIFY2(throughGpxRoute.error.isEmpty(), qPrintable(throughGpxRoute.error));
    QCOMPARE(throughGpxRoute.points, via.points);
    QVERIFY(throughGpxRoute.stopIndices.isEmpty());
    QVERIFY(!RouteProvider::followTrack({document, -1, 1}, {fixture}, QStringLiteral("car")).error.isEmpty());
    RouteProvider::TrackSelection selection{document};
    selection.connectRoutePointsStraight = true;
    const auto direct = RouteProvider::followTrack(selection, {}, QStringLiteral("car"));
    QVERIFY2(direct.error.isEmpty(), qPrintable(direct.error));
    QCOMPARE(direct.points, (QList<QPointF>{start, middle, end}));
    QVERIFY(direct.stopIndices.isEmpty());
    QVERIFY(direct.duration > 0);

    RouteProvider::TrackApproach explicitApproach;
    explicitApproach.position = {{start.y(), start.x()}, QDateTime::currentDateTimeUtc()};
    const QPointF offRoute(middle.x(), middle.y() + 0.02);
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

    const auto changedRouteEnd = RouteProvider::followTrackWithTargets(
        selection, {}, QStringLiteral("car"), explicitApproach, {}, middle, {});
    QVERIFY2(changedRouteEnd.error.isEmpty(), qPrintable(changedRouteEnd.error));
    QCOMPARE(changedRouteEnd.points, (QList<QPointF>{start, middle, end, middle}));
    QVERIFY(changedRouteEnd.stopIndices.isEmpty());

    const auto invalidStops = RouteProvider::followTrackWithTargets(
        {document, -1, 1}, {}, QStringLiteral("car"), explicitApproach, {}, end, {offRoute});
    QVERIFY(!invalidStops.error.isEmpty());

    auto reversedExplicitSelection = selection;
    reversedExplicitSelection.reverse = true;
    const auto reversedExplicit = RouteProvider::followTrackWithTargets(
        reversedExplicitSelection, {}, QStringLiteral("car"), explicitApproach, {}, end, {offRoute});
    QCOMPARE(reversedExplicit.points, explicitStop.points);
    QCOMPARE(reversedExplicit.stopIndices, explicitStop.stopIndices);

    const auto noFix = RouteProvider::followTrackWithTargets(
        selection, {}, QStringLiteral("car"), {}, {}, end, {});
    QCOMPARE(noFix.points, direct.points);
    const auto noFixStop = RouteProvider::followTrackWithTargets(
        selection, {}, QStringLiteral("car"), {}, {}, end, {offRoute});
    QVERIFY2(noFixStop.error.isEmpty(), qPrintable(noFixStop.error));
    QCOMPARE(noFixStop.points, direct.points);
    QCOMPARE(noFixStop.stopIndices.size(), 1);
    QVERIFY(!noFixStop.points.contains(offRoute));

    auto routedSelection = selection;
    routedSelection.connectRoutePointsStraight = false;
    const auto observeRouting = [](auto calculate) {
        QTcpServer server;
        if (!server.listen(QHostAddress::LocalHost))
            return std::pair{RouteProvider::Route{}, qsizetype(-1)};
        QSignalSpy connections(&server, &QTcpServer::newConnection);
        connect(&server, &QTcpServer::newConnection, &server, [&server] {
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
    };
    RouteProvider::Options routeOnlineOptions;
    routeOnlineOptions.onlineRouting = true;
    routeOnlineOptions.onlineProvider = QStringLiteral("osrm");
    routeOnlineOptions.onlineUrl = QStringLiteral("file:///invalid");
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

    RoutePlanner targetPlanner;
    targetPlanner.setProfile(RouteProvider::aircraftProfile);
    QVERIFY(targetPlanner.followTrack(selection, explicitApproach.position));
    QTRY_COMPARE(targetPlanner.state(), RoutePlanner::Ready);
    QVERIFY(targetPlanner.quickActionPoint(offRoute, 3));
    QTRY_COMPARE(targetPlanner.state(), RoutePlanner::Ready);
    QCOMPARE(targetPlanner.points(), (QList<QPointF>{start, offRoute, end}));
    QCOMPARE(targetPlanner.m_route.stopIndices, (QList<qsizetype>{1}));
    QVERIFY(targetPlanner.quickActionPoint(middle, 1));
    QTRY_COMPARE(targetPlanner.state(), RoutePlanner::Ready);
    QCOMPARE(targetPlanner.points(), (QList<QPointF>{start, offRoute, middle}));
    QSignalSpy selectionChanged(&targetPlanner, &RoutePlanner::trackSelectionChanged);
    QVERIFY(!targetPlanner.followTrack({document, -1, 1}, explicitApproach.position));
    QCOMPARE(selectionChanged.size(), 0);
    QCOMPARE(targetPlanner.state(), RoutePlanner::Ready);
    QCOMPARE(targetPlanner.m_track.document.get(), selection.document.get());
    QCOMPARE(targetPlanner.m_track.segment, selection.segment);
    QCOMPARE(targetPlanner.m_track.route, selection.route);
    QCOMPARE(targetPlanner.points(), (QList<QPointF>{start, offRoute, middle}));
    QCOMPARE(targetPlanner.m_route.stopIndices, (QList<qsizetype>{1}));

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
    auto shortDocument = std::make_shared<OsmAnd::GpxDocument>();
    auto shortRoute = std::make_shared<OsmAnd::GpxDocument::Route>();
    shortRoute->points = {gpxRoute->points.at(0), gpxRoute->points.at(1)};
    shortDocument->routes.append(shortRoute);
    RouteProvider::TrackSelection shortSelection{shortDocument};
    shortSelection.connectRoutePointsStraight = true;
    RouteProvider::TrackApproach roadApproach;
    roadApproach.routeConnections = true;
    const auto &onlineOptions = routeOnlineOptions;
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

    const auto fallbackConnector = RouteProvider::followTrackWithTargets(
        shortSelection, {}, QStringLiteral("car"), roadApproach, onlineOptions, end, {});
    QVERIFY(fallbackConnector.error.isEmpty());
    QVERIFY(!fallbackConnector.warning.isEmpty());
    QCOMPARE(fallbackConnector.points.last(), end);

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
    RouteProvider::TrackSelection reversedAttached{attached};
    reversedAttached.reverse = true;
    const auto recalculated = RouteProvider::followTrack(reversedAttached, {fixture}, QStringLiteral("car"));
    QVERIFY2(recalculated.error.isEmpty(), qPrintable(recalculated.error));
    QVERIFY(recalculated.stopIndices.isEmpty());
    QVERIFY(QLineF(recalculated.points.first(), end).length() < 0.001);
    QVERIFY(QLineF(recalculated.points.last(), start).length() < 0.001);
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

void MapViewTest::respectsTemporaryRoutingLimitations()
{
    const auto previousTimezone = qgetenv("TZ");
    const auto restoreTimezone = qScopeGuard([&] {
        if (previousTimezone.isNull())
            qunsetenv("TZ");
        else
            qputenv("TZ", previousTimezone);
        tzset();
    });
    qputenv("TZ", "Europe/Berlin");
    tzset();

    const auto fixture = QUrl::fromLocalFile(QDir(QStringLiteral(OSMLIN_ROUTING_FIXTURES))
                                            .filePath(QStringLiteral("Routing_test_68_69.obf")));
    const QPointF start(7.086225, 50.731998);
    const QPointF end(7.086723, 50.730945);
    const auto car = QStringLiteral("car");
    RouteProvider::Options options;
    options.calculationMethod = RouteProvider::CalculationMethod::StandardOnly;
    options.departureTime = 1722369401; // Tuesday 21:56 CEST, from upstream routing case 69.
    const auto restricted = RouteProvider::calculate({fixture}, start, end, car, {}, options);
    QVERIFY2(restricted.error.isEmpty(), qPrintable(restricted.error));
    const auto usesTemporarilyClosedRoad = [](const RouteProvider::Route &route) {
        return std::any_of(route.roads.cbegin(), route.roads.cend(), [](const auto &span) {
            return (span.road.id >> 6) == 1152458092;
        });
    };
    QVERIFY(!usesTemporarilyClosedRoad(restricted));
    options.considerTemporaryLimitations = false;
    const auto unrestricted = RouteProvider::calculate({fixture}, start, end, car, {}, options);
    QVERIFY2(unrestricted.error.isEmpty(), qPrintable(unrestricted.error));
    QVERIFY(usesTemporarilyClosedRoad(unrestricted));
    QVERIFY(unrestricted.distance < restricted.distance);

    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("routing.ini")), QSettings::IniFormat);
    RoutePlanner planner;
    planner.setSettings(settings);
    QVERIFY(planner.considerTemporaryLimitations());
    QVERIFY(planner.offRouteRecalculation());
    QVERIFY(planner.wrongDirectionRecalculation());
    QCOMPARE(planner.routeRecalculationDistance(), 0.0);
    planner.setOffRouteRecalculation(false);
    planner.setWrongDirectionRecalculation(false);
    planner.setRouteRecalculationDistance(200);
    planner.setRouteRecalculationDistance(-1);
    QCOMPARE(planner.routeRecalculationDistance(), 200.0);
    planner.setConsiderTemporaryLimitations(false);
    planner.setProfile(QStringLiteral("bicycle"));
    QVERIFY(planner.considerTemporaryLimitations());
    QVERIFY(planner.offRouteRecalculation());
    QVERIFY(planner.wrongDirectionRecalculation());
    QCOMPARE(planner.routeRecalculationDistance(), 0.0);
    planner.setProfile(RouteProvider::aircraftProfile);
    planner.setConsiderTemporaryLimitations(false);
    QVERIFY(planner.considerTemporaryLimitations());
    RoutePlanner restored;
    restored.setSettings(settings);
    QVERIFY(!restored.considerTemporaryLimitations());
    QVERIFY(!restored.offRouteRecalculation());
    QVERIFY(!restored.wrongDirectionRecalculation());
    QCOMPARE(restored.routeRecalculationDistance(), 200.0);
    restored.setProfile(QStringLiteral("bicycle"));
    QVERIFY(restored.considerTemporaryLimitations());
    QVERIFY(restored.wrongDirectionRecalculation());
}

void MapViewTest::selectsOfflineRoutingMethod()
{
    using Method = RouteProvider::CalculationMethod;
    const auto fixture = QUrl::fromLocalFile(QStringLiteral(OSMLIN_TEST_MAP));
    const QPointF start(24.159547, 56.92607);
    const QPointF end(24.169659, 56.923128);
    RouteProvider::Options options;
    const auto automatic = RouteProvider::calculate({fixture}, start, end, QStringLiteral("car"));
    QVERIFY2(automatic.error.isEmpty(), qPrintable(automatic.error));
    options.calculationMethod = Method::StandardOnly;
    const auto standard = RouteProvider::calculate({fixture}, start, end, QStringLiteral("car"), {}, options);
    QCOMPARE(standard.points, automatic.points);
    options.calculationMethod = Method::FastOnly;
    const auto fast = RouteProvider::calculate({fixture}, start, end, QStringLiteral("car"), {}, options);
    QVERIFY(!fast.error.isEmpty());
    QVERIFY(fast.points.isEmpty());
    const auto walking = RouteProvider::calculate({fixture}, start, end, QStringLiteral("pedestrian"), {}, options);
    QVERIFY2(walking.error.isEmpty(), qPrintable(walking.error));

    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("routing.ini")), QSettings::IniFormat);
    RoutePlanner planner;
    planner.setSettings(settings);
    QCOMPARE(planner.calculationMethod(), RoutePlanner::Automatic);
    planner.setCalculationMethod(RoutePlanner::StandardOnly);
    planner.setProfile(QStringLiteral("bicycle"));
    QCOMPARE(planner.calculationMethod(), RoutePlanner::Automatic);
    planner.setCalculationMethod(RoutePlanner::FastOnly);
    planner.setProfile(QStringLiteral("pedestrian"));
    QVERIFY(!planner.supportsFastRouting());
    planner.setCalculationMethod(RoutePlanner::FastOnly);
    QCOMPARE(planner.calculationMethod(), RoutePlanner::Automatic);
    settings.setValue(QStringLiteral("routing/calculationMethod/motorcycle"), 99);
    RoutePlanner restored;
    restored.setSettings(settings);
    QCOMPARE(restored.calculationMethod(), RoutePlanner::StandardOnly);
    restored.setProfile(QStringLiteral("bicycle"));
    QCOMPARE(restored.calculationMethod(), RoutePlanner::FastOnly);
    restored.setProfile(QStringLiteral("motorcycle"));
    QCOMPARE(restored.calculationMethod(), RoutePlanner::Automatic);
}

void MapViewTest::routesWithFastCoverage()
{
    const auto path = qEnvironmentVariable("OSMLIN_TEST_MONACO");
    if (path.isEmpty())
        QSKIP("Set OSMLIN_TEST_MONACO to a standard Monaco OBF with bicycle fast routing data.");
    const QList maps{QUrl::fromLocalFile(path)};
    const auto profile = QStringLiteral("bicycle");
    const QPointF start(7.4145, 43.7270);
    const QPointF stop(7.4245, 43.7369);
    const QPointF end(7.4388, 43.7514);
    const auto automatic = RouteProvider::calculate(maps, start, end, profile, {stop});
    QVERIFY2(automatic.error.isEmpty(), qPrintable(automatic.error));
    RouteProvider::Options options;
    options.calculationMethod = RouteProvider::CalculationMethod::FastOnly;
    const auto fast = RouteProvider::calculate(maps, start, end, profile, {stop}, options);
    QVERIFY2(fast.error.isEmpty(), qPrintable(fast.error));
    QCOMPARE(fast.points, automatic.points);
    QCOMPARE(fast.stopIndices.size(), 1);
    QVERIFY(fast.stopIndices.first() > 0 && fast.stopIndices.first() < fast.points.size() - 1);
    QVERIFY(QLineF(fast.points.first(), start).length() < 0.001);
    QVERIFY(QLineF(fast.points.last(), end).length() < 0.001);
    QVERIFY(fast.distance > 1000 && fast.distance < 10000);
    QVERIFY(fast.duration > 0);
    QVERIFY(!fast.roads.isEmpty());

    options.avoidedRoads.append(fast.roads.first().road);
    const auto incompatible = RouteProvider::calculate(maps, start, end, profile, {}, options);
    QVERIFY(!incompatible.error.isEmpty());
    QVERIFY(incompatible.points.isEmpty());
}

void MapViewTest::routesWithDerivedProfiles()
{
    const auto hasParameter = [](const QString &profile, const QString &id) {
        const auto parameters = RouteProvider::availableParameters(profile);
        return std::any_of(parameters.cbegin(), parameters.cend(),
                           [&id](const auto &parameter) { return parameter.id == id; });
    };
    QVERIFY(hasParameter(QStringLiteral("car"), QStringLiteral("allow_private")));
    QVERIFY(hasParameter(QStringLiteral("motorcycle"), QStringLiteral("allow_private")));
    QVERIFY(hasParameter(QStringLiteral("truck"), QStringLiteral("allow_private_for_truck")));
    QVERIFY(!hasParameter(QStringLiteral("car"), QStringLiteral("allow_private_for_truck")));
    QVERIFY(!hasParameter(QStringLiteral("truck"), QStringLiteral("allow_private")));
    QVERIFY(!RouteProvider::availableParameters(QStringLiteral("horse")).isEmpty());
    QVERIFY(RouteProvider::availableParameters(QStringLiteral("unknown")).isEmpty());

    // OsmAnd's test_routing.json, case 89: prefer the designated motorcycle lane.
    const auto fixture = QUrl::fromLocalFile(QDir(QStringLiteral(OSMLIN_ROUTING_FIXTURES))
        .filePath(QStringLiteral("Routing_test_89_motorcycle_designated_lane.obf")));
    const QPointF start(101.66, 3.114);
    const QPointF end(101.636276, 3.1106);
    const auto route = RouteProvider::calculate({fixture}, start, end, QStringLiteral("motorcycle"));
    QVERIFY2(route.error.isEmpty(), qPrintable(route.error));
    const auto includesRoad = [&route](qint64 id) {
        return std::any_of(route.roads.cbegin(), route.roads.cend(),
                           [id](const auto &span) { return (span.road.id >> 6) == id; });
    };
    QVERIFY(includesRoad(498304330));
    QVERIFY(!includesRoad(138843889));
    QVERIFY(RouteProvider::nearbyRoad({fixture}, route.points.at(route.points.size() / 2),
                                     QStringLiteral("motorcycle")).has_value());
}

void MapViewTest::routesAircraftWithoutOfflineData()
{
    const QPointF start(178.0, 60.0);
    const QPointF via(-175.0, 66.0);
    const QPointF end(-168.5, 65.5);
    const auto coordinate = [](const QPointF &point) { return QGeoCoordinate(point.y(), point.x()); };
    const auto route = RouteProvider::calculate({}, start, end, RouteProvider::aircraftProfile, {via});
    QVERIFY2(route.error.isEmpty(), qPrintable(route.error));
    QCOMPARE(route.points.constFirst(), start);
    QCOMPARE(route.points.constLast(), end);
    QCOMPARE(route.stopIndices.size(), 1);
    QCOMPARE(route.points.at(route.stopIndices.constFirst()), via);
    QCOMPARE(route.steps.size(), 2);
    QCOMPARE(route.steps.at(1).pointIndex, route.stopIndices.constFirst());
    QCOMPARE(route.edgeTimes.size(), route.points.size() - 1);
    QVERIFY(route.points.size() > 5);
    double measuredDistance = 0;
    for (qsizetype i = 1; i < route.points.size(); ++i) {
        const double distance = coordinate(route.points.at(i - 1)).distanceTo(coordinate(route.points.at(i)));
        QVERIFY(distance > 0 && distance < 50000);
        QVERIFY(std::abs(route.edgeTimes.at(i - 1) * 200 - distance) < 0.1);
        measuredDistance += distance;
        QVERIFY(std::abs(route.points.at(i).x()) > 160);
    }
    QVERIFY(std::abs(route.distance - measuredDistance) < 0.1);
    QVERIFY(std::abs(route.duration * 200 - measuredDistance) < 0.1);
    QVERIFY(route.gpx);
    QCOMPARE(route.gpx->creator, QStringLiteral("OsmAndRouterV2"));
    QCOMPARE(route.gpx->tracks.constFirst()->segments.constFirst()->points.size(), route.points.size());
    QCOMPARE(route.gpx->points.size(), 2);
    for (const auto &point : route.gpx->points)
        QCOMPARE(point->description, point->name);
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    Tracks tracks(directory.path());
    route.gpx->metadata = std::make_shared<OsmAnd::GpxDocument::Metadata>();
    route.gpx->metadata->description = QStringLiteral("Flight metadata");
    route.gpx->tracks.first()->description = QStringLiteral("Flight track");
    QVERIFY(tracks.saveRoute(*route.gpx, QStringLiteral("Flight"), false));
    const auto saved = OsmAnd::GpxDocument::loadFrom(directory.filePath(QStringLiteral("Flight.gpx")));
    QVERIFY(saved);
    QCOMPARE(saved->creator, QStringLiteral("OsmAndRouterV2"));
    QVERIFY(saved->metadata);
    QCOMPARE(saved->metadata->description, QStringLiteral("Flight metadata"));
    QCOMPARE(saved->tracks.first()->name, QStringLiteral("Flight"));
    QCOMPARE(saved->tracks.first()->description, QStringLiteral("Flight track"));
    QCOMPARE(saved->points.size(), 2);
    for (const auto &point : saved->points)
        QCOMPARE(point->description, point->name);
    const auto &savedPoints = saved->tracks.first()->segments.first()->points;
    QCOMPARE(savedPoints.size(), route.points.size());
    double savedDistance = 0;
    for (qsizetype i = 1; i < savedPoints.size(); ++i) {
        const auto &a = savedPoints.at(i - 1)->position;
        const auto &b = savedPoints.at(i)->position;
        savedDistance += QGeoCoordinate(a.latitude, a.longitude).distanceTo(QGeoCoordinate(b.latitude, b.longitude));
    }
    QVERIFY(std::abs(savedDistance - route.distance) < 1.0);
    QVERIFY(route.roads.isEmpty());

    for (const auto &failed : {
             RouteProvider::calculate({}, start, start, RouteProvider::aircraftProfile),
             RouteProvider::calculate({}, start, end, RouteProvider::aircraftProfile, {{0, 91}})}) {
        QVERIFY(!failed.error.isEmpty());
        QVERIFY(failed.points.isEmpty());
        QVERIFY(!failed.gpx);
    }
    RoutePlanner planner;
    planner.setProfile(RouteProvider::aircraftProfile);
    planner.setProfile(QStringLiteral("unknown"));
    QCOMPARE(planner.profile(), RouteProvider::aircraftProfile);
    QVERIFY(!planner.canAvoidRoad());
    QVERIFY(planner.beginThrough({start, via, end}));
    QTRY_COMPARE(planner.state(), RoutePlanner::Ready);
    QCOMPARE(planner.points(), route.points);
    QVERIFY(planner.canSaveTrack());
}

void MapViewTest::sortsRouteStopsByDistance()
{
    RoutePlanner planner;
    planner.setProfile(RouteProvider::aircraftProfile);
    QSignalSpy changes(&planner, &RoutePlanner::stopsChanged);
    planner.sortStopsByDistance();
    QCOMPARE(changes.size(), 0);

    const QPointF start(0, 0), early(1, 0), late(3, 0), destination(2, 0);
    QVERIFY(planner.beginThrough({start, late, early, destination}));
    QTRY_COMPARE(planner.state(), RoutePlanner::Ready);
    QCOMPARE(changes.size(), 1);
    planner.sortStopsByDistance();
    QCOMPARE(planner.stops(), (QList<QPointF>{early, late}));
    QCOMPARE(changes.size(), 2);
    QTRY_COMPARE(planner.state(), RoutePlanner::Ready);
    QCOMPARE(planner.points().first(), start);
    QCOMPARE(planner.points().last(), destination);
    planner.sortStopsByDistance();
    QCOMPARE(changes.size(), 2);
    QCOMPARE(planner.state(), RoutePlanner::Ready);

    planner.sortStopsByDistance(QGeoCoordinate(0, 4));
    QCOMPARE(planner.stops(), (QList<QPointF>{late, early}));
    QCOMPARE(changes.size(), 3);
    QTRY_COMPARE(planner.state(), RoutePlanner::Ready);
    QCOMPARE(planner.points().first(), start);
    QCOMPARE(planner.points().last(), destination);
    const auto originalPoints = planner.points();
    planner.beginStopEdit();
    planner.sortStopsByDistance();
    QCOMPARE(planner.draftStops(), (QList<QPointF>{early, late}));
    QCOMPARE(planner.stops(), (QList<QPointF>{late, early}));
    QCOMPARE(planner.points(), originalPoints);
    QCOMPARE(changes.size(), 3);
    planner.cancelStopEdit();
    QCOMPARE(planner.stops(), (QList<QPointF>{late, early}));
    QCOMPARE(planner.points(), originalPoints);
    planner.beginStopEdit();
    planner.removeStop(0);
    QCOMPARE(planner.draftStops(), (QList<QPointF>{early}));
    QVERIFY(planner.applyStopEdit());
    QCOMPARE(planner.stops(), (QList<QPointF>{early}));
    QCOMPARE(changes.size(), 4);
    QTRY_COMPARE(planner.state(), RoutePlanner::Ready);
    planner.startGuidance();
    QVERIFY(planner.guiding());
    planner.sortStopsByDistance();
    QCOMPARE(changes.size(), 4);

    RoutePlanner linked;
    NavigationLink link;
    link.profile = RouteProvider::aircraftProfile;
    link.end = QGeoCoordinate(0, 1);
    link.stops = {QGeoCoordinate(0, 4), QGeoCoordinate(0, 2), QGeoCoordinate(0, 3)};
    linked.beginLinkedRoute(link, {});
    QCOMPARE(linked.state(), RoutePlanner::PickStart);
    linked.beginStopEdit();
    linked.sortStopsByDistance();
    QCOMPARE(linked.draftStops(), (QList<QPointF>{{4, 0}, {3, 0}, {2, 0}}));
    QVERIFY(linked.applyStopEdit());
    QCOMPARE(linked.state(), RoutePlanner::PickStart);
    QCOMPARE(linked.stops(), (QList<QPointF>{{4, 0}, {3, 0}, {2, 0}}));
    linked.choosePoint({5, 0});
    QTRY_COMPARE(linked.state(), RoutePlanner::Ready);
    QCOMPARE(linked.points().first(), QPointF(5, 0));
    QCOMPARE(linked.points().last(), QPointF(1, 0));

    RoutePlanner inserted;
    inserted.setProfile(RouteProvider::aircraftProfile);
    QVERIFY(inserted.beginThrough({start, late, destination}));
    QTRY_COMPARE(inserted.state(), RoutePlanner::Ready);
    QVERIFY(inserted.insertStop(early, 0));
    QCOMPARE(inserted.stops(), (QList<QPointF>{early, late}));
    QTRY_COMPARE(inserted.state(), RoutePlanner::Ready);
    QCOMPARE(inserted.points().last(), destination);
    const QPointF last(4, 0), final(5, 0);
    QVERIFY(inserted.insertStop(last, 1));
    QCOMPARE(inserted.stops(), (QList<QPointF>{early, late, last}));
    QTRY_COMPARE(inserted.state(), RoutePlanner::Ready);
    QCOMPARE(inserted.points().last(), destination);
    QVERIFY(!inserted.insertStop(last, 0));
    QVERIFY(!inserted.insertStop(QPointF(0, 91), 0));
    QVERIFY(!inserted.insertStop(final, 3));
    QVERIFY(inserted.insertStop(final, 2));
    QCOMPARE(inserted.stops(), (QList<QPointF>{early, late, last, destination}));
    QTRY_COMPARE(inserted.state(), RoutePlanner::Ready);
    QCOMPARE(inserted.points().last(), final);
    inserted.startGuidance();
    QVERIFY(inserted.guiding());
    QVERIFY(!inserted.insertStop(QPointF(6, 0), 0));
    QCOMPARE(inserted.points().last(), final);
    inserted.pauseGuidance();
    QVERIFY(inserted.guidancePaused());
    const auto pausedStops = inserted.stops();
    const auto pausedPoints = inserted.points();
    QVERIFY(!inserted.insertStop(QPointF(6, 0), 0));
    inserted.moveStop(0, 1);
    inserted.removeStop(0);
    inserted.sortStopsByDistance(QGeoCoordinate(0, 8));
    QCOMPARE(inserted.stops(), pausedStops);
    QCOMPARE(inserted.points(), pausedPoints);
    QVERIFY(inserted.guidancePaused());
    inserted.stopGuidance();
    inserted.removeStop(0);
    QCOMPARE(inserted.stops().size(), pausedStops.size() - 1);

    RoutePlanner quick;
    quick.setProfile(RouteProvider::aircraftProfile);
    QVERIFY(quick.quickActionPoint(start, 0));
    QCOMPARE(quick.state(), RoutePlanner::PickDestination);
    quick.choosePoint(destination);
    QTRY_COMPARE(quick.state(), RoutePlanner::Ready);
    QVERIFY(quick.quickActionPoint(early, 3));
    QCOMPARE(quick.stops(), (QList<QPointF>{early}));
    QVERIFY(quick.quickActionPoint(final, 2));
    QCOMPARE(quick.stops(), (QList<QPointF>{early, destination}));
    QTRY_COMPARE(quick.state(), RoutePlanner::Ready);
    QCOMPARE(quick.points().last(), final);
    QVERIFY(quick.quickActionPoint(last, 1));
    QTRY_COMPARE(quick.state(), RoutePlanner::Ready);
    QCOMPARE(quick.points().last(), last);
    QVERIFY(quick.quickActionPoint(QPointF(6, 0), 0));
    QTRY_COMPARE(quick.state(), RoutePlanner::Ready);
    QCOMPARE(quick.points().first(), QPointF(6, 0));
    QVERIFY(!quick.quickActionPoint(QPointF(0, 91), 1));
    QVERIFY(quick.quickActionPoint(early, 1));
    QTRY_COMPARE(quick.state(), RoutePlanner::Ready);
    QCOMPARE(quick.points().last(), early);
    QCOMPARE(quick.stops(), (QList<QPointF>{early, destination}));

    QTemporaryDir quickDirectory;
    QVERIFY(quickDirectory.isValid());
    QSettings quickSettings(quickDirectory.filePath(QStringLiteral("guidance-actions.ini")), QSettings::IniFormat);
    RoutePlanner activeQuick;
    activeQuick.setSettings(quickSettings);
    activeQuick.setProfile(RouteProvider::aircraftProfile);
    QVERIFY(activeQuick.beginThrough({start, early, destination}));
    QTRY_COMPARE(activeQuick.state(), RoutePlanner::Ready);
    activeQuick.startGuidance();
    QVERIFY(!activeQuick.quickActionPoint(last, 1)); // A current fix is required.
    const QGeoPositionInfo quickFix(QGeoCoordinate(start.y(), start.x()), QDateTime::currentDateTimeUtc());
    activeQuick.updatePosition(quickFix);
    QVERIFY(activeQuick.quickActionPoint(last, 1));
    QTRY_COMPARE(activeQuick.state(), RoutePlanner::Ready);
    QVERIFY(activeQuick.guiding());
    QCOMPARE(activeQuick.nextTarget(), QGeoCoordinate(early.y(), early.x()));
    QCOMPARE(quickSettings.value(QStringLiteral("navigation/activeRoute")).toMap()
                 .value(QStringLiteral("destination")).toPointF(), last);
    QVERIFY(activeQuick.quickActionRemoveNext());
    QTRY_COMPARE(activeQuick.state(), RoutePlanner::Ready);
    QVERIFY(activeQuick.guiding());
    QCOMPARE(activeQuick.nextTarget(), QGeoCoordinate(last.y(), last.x()));
    activeQuick.pauseGuidance();
    QVERIFY(activeQuick.quickActionPoint(final, 3));
    QTRY_COMPARE(activeQuick.state(), RoutePlanner::Ready);
    QVERIFY(activeQuick.guidancePaused());
    QCOMPARE(activeQuick.nextTarget(), QGeoCoordinate(final.y(), final.x()));
    QVERIFY(activeQuick.quickActionRemoveNext());
    QTRY_COMPARE(activeQuick.state(), RoutePlanner::Ready);
    QVERIFY(activeQuick.guidancePaused());
    QVERIFY(activeQuick.quickActionRemoveNext());
    QVERIFY(activeQuick.arrivalPending());

    // The draft combines additions, reordering and removal without touching the route.
    RoutePlanner draft;
    draft.setProfile(RouteProvider::aircraftProfile);
    QVERIFY(draft.beginThrough({start, early, late, destination}));
    QTRY_COMPARE(draft.state(), RoutePlanner::Ready);
    QSignalSpy selectedTargets(&draft, &RoutePlanner::navigationTargetSelected);
    const auto originalRoute = draft.points();
    draft.beginStopEdit();
    QVERIFY(draft.insertStop(last, 1, QStringLiteral("Discarded stop")));
    draft.moveStop(2, 0);
    draft.removeStop(1);
    QCOMPARE(draft.draftStops(), (QList<QPointF>{last, late}));
    QCOMPARE(draft.stops(), (QList<QPointF>{early, late}));
    QCOMPARE(draft.points(), originalRoute);
    draft.cancelStopEdit();
    QVERIFY(selectedTargets.isEmpty());
    QCOMPARE(draft.stops(), (QList<QPointF>{early, late}));
    QCOMPARE(draft.points(), originalRoute);

    draft.beginStopEdit();
    QVERIFY(draft.insertStop(last, 1, QStringLiteral("Removed address"), true));
    draft.removeStop(2);
    QVERIFY(draft.insertStop(last, 1));
    draft.moveStop(2, 0);
    draft.removeStop(1);
    QVERIFY(draft.insertStop(final, 2));
    QCOMPARE(draft.points(), originalRoute);
    QVERIFY(draft.applyStopEdit());
    QCOMPARE(selectedTargets.size(), 2);
    QCOMPARE(selectedTargets.at(0), (QList<QVariant>{final, QString{}, false}));
    QCOMPARE(selectedTargets.at(1), (QList<QVariant>{last, QString{}, false}));
    QCOMPARE(draft.stops(), (QList<QPointF>{last, late, destination}));
    QTRY_COMPARE(draft.state(), RoutePlanner::Ready);
    QCOMPARE(draft.points().first(), start);
    QCOMPARE(draft.points().last(), final);

    // A replacement destination can coincide with a newly added stop.
    // Their independently selected address metadata must remain distinct.
    RoutePlanner coincident;
    coincident.setProfile(RouteProvider::aircraftProfile);
    QVERIFY(coincident.beginThrough({start, destination}));
    QTRY_COMPARE(coincident.state(), RoutePlanner::Ready);
    QSignalSpy coincidentTargets(&coincident, &RoutePlanner::navigationTargetSelected);
    coincident.beginStopEdit();
    QVERIFY(coincident.insertStop(last, 1, QStringLiteral("Address stop"), true));
    QVERIFY(coincident.replaceDraftEndpoint(last, false, QStringLiteral("Coordinate destination"), false));
    QVERIFY(coincident.applyStopEdit());
    QCOMPARE(coincidentTargets.size(), 2);
    QCOMPARE(coincidentTargets.at(0), (QList<QVariant>{last, QStringLiteral("Coordinate destination"), false}));
    QCOMPARE(coincidentTargets.at(1), (QList<QVariant>{last, QStringLiteral("Address stop"), true}));

    draft.beginStopEdit();
    draft.removeStop(0);
    QVERIFY(draft.quickActionPoint(QPointF(6, 0), 0));
    QVERIFY(!draft.applyStopEdit());
    QCOMPARE(draft.stops(), (QList<QPointF>{last, late, destination}));
    draft.cancelStopEdit();
    QTRY_COMPARE(draft.state(), RoutePlanner::Ready);
    draft.beginStopEdit();
    draft.removeStop(0);
    QVERIFY(draft.quickActionPoint(QPointF(7, 0), 1));
    QVERIFY(!draft.applyStopEdit());
    draft.cancelStopEdit();
    QCOMPARE(draft.stops(), (QList<QPointF>{last, late, destination}));

    // This ordering is a 2-opt local minimum but not the shortest fixed-end path.
    RoutePlanner optimum;
    optimum.setProfile(RouteProvider::aircraftProfile);
    QVERIFY(optimum.beginThrough({{0, 0}, {3, 2}, {9, 2}, {6, 1}, {2, 6}, {5, 2}, {9, 9}}));
    QTRY_COMPARE(optimum.state(), RoutePlanner::Ready);
    optimum.beginStopEdit();
    optimum.sortStopsByDistance();
    QCOMPARE(optimum.draftStops(), (QList<QPointF>{{2, 6}, {3, 2}, {5, 2}, {6, 1}, {9, 2}}));
    QCOMPARE(optimum.stops(), (QList<QPointF>{{3, 2}, {9, 2}, {6, 1}, {2, 6}, {5, 2}}));
    QVERIFY(optimum.applyStopEdit());
    QTRY_COMPARE(optimum.state(), RoutePlanner::Ready);
    QCOMPARE(optimum.points().last(), QPointF(9, 9));

    // Replacing an endpoint with an existing intermediate must not delete it.
    QVERIFY(optimum.quickActionPoint(QPointF(3, 2), 1));
    QTRY_COMPARE(optimum.state(), RoutePlanner::Ready);
    QCOMPARE(optimum.stops(), (QList<QPointF>{{2, 6}, {3, 2}, {5, 2}, {6, 1}, {9, 2}}));
}

void MapViewTest::replacesRouteEndpointsWithTouch()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    SearchHistory history(directory.filePath(QStringLiteral("search-history.json")));
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                 {QStringLiteral("searchHistory"), QVariant::fromValue(&history)}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window);
    QVERIFY(QTest::qWaitForWindowExposed(window));
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    auto *planner = map->routePlanner();
    planner->setProfile(RouteProvider::aircraftProfile);
    const QPointF oldStart(24.15, 56.92);
    const QPointF oldDestination(24.18, 56.93);
    const QList<QPointF> intermediateStops{{24.16, 56.92}, {24.17, 56.92}};
    QVERIFY(planner->beginThrough({oldStart, intermediateStops.first(), intermediateStops.last(), oldDestination}));
    QTRY_COMPARE(planner->state(), RoutePlanner::Ready);
    QSignalSpy selectedTargets(planner, &RoutePlanner::navigationTargetSelected);
    const auto originalRoute = planner->points();

    auto *touch = QTest::createTouchDevice();
    const auto item = [window](const QString &name) { return sceneItem(window->contentItem(), name); };
    const auto tap = [window, touch, &item](const QString &name, const QString &within = {}) {
        const auto find = [&] {
            if (within.isEmpty())
                return item(name);
            auto *page = item(within);
            return page ? sceneItem(page, name) : nullptr;
        };
        QQuickItem *button = nullptr;
        QTRY_VERIFY2((button = find()) && button->isVisible(), qPrintable(name));
        revealControl(button);
        QVERIFY(!window->grabWindow().isNull());
        const auto point = sceneCenter(button);
        QVERIFY2(window->contentItem()->contains(point), qPrintable(name));
        QTest::touchEvent(window, touch).press(0, point, window);
        QTest::touchEvent(window, touch).release(0, point, window);
    };
    const auto choosePoint = [window, &item, &tap](const QString &button, const QString &coordinates) {
        tap(button);
        tap(QStringLiteral("routePointSearch"));
        waitForLayers(window);
        tap(QStringLiteral("placeQuery"));
        const auto *query = item(QStringLiteral("placeQuery"));
        if (!query || !query->hasActiveFocus())
            saveScreenshot(window, QStringLiteral("phone-route-endpoint-search-focus.png"));
        QTRY_VERIFY(query && query->hasActiveFocus());
        QTest::keyClick(window, Qt::Key_A, Qt::ControlModifier);
        for (const auto character : coordinates) {
            const auto key = character == u'.' ? Qt::Key_Period
                : character == u',' ? Qt::Key_Comma
                : static_cast<Qt::Key>(Qt::Key_0 + character.digitValue());
            QTest::keyClick(window, key);
        }
        QCOMPARE(query->property("text").toString(), coordinates);
        QTRY_VERIFY(item(QStringLiteral("searchResult"))
                    && item(QStringLiteral("searchResult"))->property("placeDetail").toString() == QStringLiteral("Coordinates"));
        tap(QStringLiteral("searchResult"));
        QTRY_VERIFY(!item(QStringLiteral("placeQuery")));
        waitForLayers(window);
    };

    const auto from = QStringLiteral("planRouteFrom");
    const auto to = QStringLiteral("planRouteTo");
    QTRY_VERIFY(item(from) && item(from)->property("text").toString().contains(QStringLiteral("56.92000")));
    QTRY_VERIFY(item(to) && item(to)->property("text").toString().contains(QStringLiteral("56.93000")));
    choosePoint(from, QStringLiteral("56.91,24.14"));
    QCOMPARE(planner->draftStart(), QGeoCoordinate(56.91, 24.14));
    QCOMPARE(history.count(), 0);
    QCOMPARE(planner->points(), originalRoute);
    tap(QStringLiteral("cancelRouteStops"));
    QTRY_VERIFY(!item(QStringLiteral("routeStopsPage")));
    QCOMPARE(planner->points(), originalRoute);
    QCOMPARE(planner->stops(), intermediateStops);

    tap(to);
    tap(QStringLiteral("routePointAddress"));
    QTRY_COMPARE(map->search()->addressMode(), MapSearch::Address);
    QTRY_VERIFY(item(QStringLiteral("routePointSearchPage")));
    QVERIFY(QMetaObject::invokeMethod(item(QStringLiteral("routePointSearchPage")), "closeRequested"));
    QTRY_VERIFY(!item(QStringLiteral("placeQuery")));
    tap(QStringLiteral("cancelRouteStops"));
    QTRY_VERIFY(!item(QStringLiteral("routeStopsPage")));
    QCOMPARE(planner->points(), originalRoute);

    choosePoint(to, QStringLiteral("56.94,24.19"));
    QCOMPARE(history.count(), 0);
    const QPointF matchingPoint(24.13, 56.90);
    QVERIFY(history.record(QStringLiteral("Matching route point"), {}, matchingPoint));
    const auto matchingBefore = history.backupEntries();
    tap(QStringLiteral("replaceRouteStart"));
    tap(QStringLiteral("routePointSearch"));
    waitForLayers(window);
    map->search()->setQuery(QStringLiteral("Matching route point"));
    QTRY_VERIFY(item(QStringLiteral("matchingSearchHistoryEntry")));
    saveScreenshot(window, QStringLiteral("phone-route-matching-history.png"));
    tap(QStringLiteral("matchingSearchHistoryEntry"));
    QTRY_VERIFY(!item(QStringLiteral("placeQuery")));
    waitForLayers(window);
    QCOMPARE(planner->draftStart(), QGeoCoordinate(56.90, 24.13));
    QCOMPARE(history.backupEntries(), matchingBefore);
    choosePoint(QStringLiteral("replaceRouteStart"), QStringLiteral("56.91,24.14"));
    const QPointF namedStop(24.175, 56.925);
    QVERIFY(history.clear());
    QVERIFY(history.record(QStringLiteral("Riverside stop"), {}, namedStop));
    const auto historyBefore = history.backupEntries();
    tap(QStringLiteral("addRouteStop"), QStringLiteral("routeStopsPage"));
    tap(QStringLiteral("routePointSearch"));
    QTRY_VERIFY(item(QStringLiteral("placeQuery")));
    waitForLayers(window);
    map->search()->setQuery(QString());
    QTRY_VERIFY(item(QStringLiteral("searchHistoryTab")) && item(QStringLiteral("searchHistoryTab"))->isVisible());
    tap(QStringLiteral("searchHistoryTab"));
    QTRY_VERIFY(item(QStringLiteral("searchHistoryEntry"))
        && item(QStringLiteral("searchHistoryEntry"))->property("text").toString() == QStringLiteral("Riverside stop"));
    saveScreenshot(window, QStringLiteral("phone-route-history-selection.png"));
    tap(QStringLiteral("searchHistoryEntry"));
    QTRY_VERIFY(!item(QStringLiteral("placeQuery")));
    waitForLayers(window);
    auto expectedStops = intermediateStops;
    expectedStops.append(namedStop);
    QCOMPARE(planner->draftStart(), QGeoCoordinate(56.91, 24.14));
    QCOMPARE(planner->draftDestination(), QGeoCoordinate(56.94, 24.19));
    QCOMPARE(planner->draftStops(), expectedStops);
    QCOMPARE(history.backupEntries(), historyBefore);
    QCOMPARE(planner->points(), originalRoute);
    QVERIFY(selectedTargets.isEmpty());
    saveScreenshot(window, QStringLiteral("phone-route-endpoint-draft.png"));
    tap(QStringLiteral("applyRouteStops"));
    QTRY_VERIFY(!item(QStringLiteral("routeStopsPage")));
    QTRY_COMPARE(planner->state(), RoutePlanner::Ready);
    QCOMPARE(planner->points().first(), QPointF(24.14, 56.91));
    QCOMPARE(planner->points().last(), QPointF(24.19, 56.94));
    QCOMPARE(planner->stops(), expectedStops);
    QCOMPARE(selectedTargets.size(), 2);
    QCOMPARE(selectedTargets.at(0), (QList<QVariant>{QPointF(24.19, 56.94), QString{}, false}));
    QCOMPARE(selectedTargets.at(1), (QList<QVariant>{namedStop, QStringLiteral("Riverside stop"), false}));
    QTRY_VERIFY(item(from) && item(from)->property("text").toString().contains(QStringLiteral("56.91000")));
    QTRY_VERIFY(item(to) && item(to)->property("text").toString().contains(QStringLiteral("56.94000")));
    tap(QStringLiteral("reverseRoute"));
    QTRY_COMPARE(planner->state(), RoutePlanner::Ready);
    QTRY_VERIFY(item(from) && item(from)->property("text").toString().contains(QStringLiteral("56.94000")));
    QTRY_VERIFY(item(to) && item(to)->property("text").toString().contains(QStringLiteral("56.91000")));

    const auto committedStops = planner->stops();
    choosePoint(QStringLiteral("planRouteAddStop"), QStringLiteral("56.93,24.18"));
    QCOMPARE(planner->stops(), committedStops);
    QCOMPARE(planner->draftStops().size(), committedStops.size() + 1);
    QCOMPARE(planner->draftStops().last(), QPointF(24.18, 56.93));
    tap(QStringLiteral("cancelRouteStops"));
    QTRY_VERIFY(!item(QStringLiteral("routeStopsPage")));
    QCOMPARE(planner->stops(), committedStops);
}

void MapViewTest::plansRouteWithTouch()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    Tracks tracks(directory.path());
    SearchHistory history(directory.filePath(QStringLiteral("search-history.json")));
    QSettings settings(directory.filePath(QStringLiteral("widget-settings.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    profiles.setSpeedUnit(UnitFormatter::KilometersPerHour);
    const auto fixture = QUrl::fromLocalFile(QStringLiteral(OSMLIN_TEST_MAP));
    const QPointF start(24.159547, 56.92607);
    const QPointF end(24.169659, 56.923128);
    auto *source = new TestPositionSource;
    MapLocation location(source);
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                 {QStringLiteral("location"), QVariant::fromValue(&location)},
                                 {QStringLiteral("profiles"), QVariant::fromValue(&profiles)},
                                 {QStringLiteral("searchHistory"), QVariant::fromValue(&history)},
                                 {QStringLiteral("tracks"), QVariant::fromValue(&tracks)}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window);
    QVERIFY(QTest::qWaitForWindowExposed(window));
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    map->restoreMaps({fixture}, start, 16);
    QTRY_COMPARE(map->openedMaps(), QList<QUrl>{fixture});
    QTRY_VERIFY(QLineF(map->center(), start).length() < 0.00001);

    auto *planner = map->routePlanner();
    QVERIFY(profiles.setWidgetVisible(QStringLiteral("streetName"), true));
    auto *action = window->findChild<QObject *>(QStringLiteral("routeAction"));
    QVERIFY(action);
    QVERIFY(QMetaObject::invokeMethod(action, "trigger"));
    QCOMPARE(planner->state(), RoutePlanner::PickStart);
    auto *touch = QTest::createTouchDevice();
    const auto tap = [window, touch](const QPoint &point) {
        QTest::touchEvent(window, touch).press(0, point, window);
        QTest::touchEvent(window, touch).release(0, point, window);
    };
    tap(sceneCenter(map));
    QTRY_COMPARE(planner->state(), RoutePlanner::PickDestination);
    map->showPlace(end);
    QTRY_VERIFY(QLineF(map->center(), end).length() < 0.00001);
    tap(sceneCenter(map));
    QTRY_COMPARE_WITH_TIMEOUT(planner->state(), RoutePlanner::Ready, 15000);
    QVERIFY(!planner->points().isEmpty());
    QVERIFY(!planner->summary().isEmpty());
    QTRY_VERIFY(showsRoute(mapImage(window)));
    saveScreenshot(window, QStringLiteral("phone-route.png"));

    const auto original = planner->points();
    QCOMPARE(planner->navigationTargets().size(), 1);
    const auto originalDestination = planner->navigationTargets().last();
    QList<QPointF> selectedStops;
    for (const auto index : {original.size() / 3, 2 * original.size() / 3}) {
        map->showPlace(original.at(index));
        const auto center = sceneCenter(map);
        QTest::touchEvent(window, touch).press(0, center, window);
        QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("placePanel"))->isVisible());
        QTest::touchEvent(window, touch).release(0, center, window);
        const auto selected = sceneItem(window->contentItem(), QStringLiteral("placePanel"))->property("location").toPointF();
        QVERIFY(!selectedStops.contains(selected));
        selectedStops.append(selected);
        tapPlaceAction(window, touch, "addRouteStop");
        QQuickItem *insertLast = nullptr;
        QTRY_VERIFY((insertLast = sceneItem(window->contentItem(), QStringLiteral("insertLastStop")))
                    && insertLast->isVisible());
        tap(sceneCenter(insertLast));
        QTRY_COMPARE(planner->stops(), selectedStops);
        QTRY_COMPARE_WITH_TIMEOUT(planner->state(), RoutePlanner::Ready, 15000);
        QCOMPARE(planner->navigationTargets(), selectedStops + QList<QPointF>{originalDestination});
    }
    QCOMPARE(planner->stops().size(), 2);
    const auto initialStops = planner->stops();
    auto *stops = sceneItem(window->contentItem(), QStringLiteral("routeStops"));
    QVERIFY(stops);
    QTRY_VERIFY(stops->isVisible());
    // Let Flow lay the newly visible route buttons out before mapping the tap.
    QVERIFY(!window->grabWindow().isNull());
    tap(sceneCenter(stops));
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("routeStopsPage")));
    waitForLayers(window);
    saveScreenshot(window, QStringLiteral("phone-route-stops.png"));
    auto *earlier = sceneItem(window->contentItem(), QStringLiteral("moveRouteStopUp1"));
    QVERIFY(earlier);
    const auto routeBeforeEdit = planner->points();
    tap(sceneCenter(earlier));
    QTRY_COMPARE(planner->draftStops().first(), initialStops.last());
    QCOMPARE(planner->stops(), initialStops);
    QCOMPARE(planner->points(), routeBeforeEdit);
    auto *sort = sceneItem(window->contentItem(), QStringLiteral("sortRouteStops"));
    QVERIFY(sort && sort->isEnabled());
    tap(sceneCenter(sort));
    QTRY_COMPARE(planner->draftStops(), initialStops);
    saveScreenshot(window, QStringLiteral("phone-sorted-route-stops.png"));
    const auto remove = [window] { return sceneItem(window->contentItem(), QStringLiteral("removeRouteStop0")); };
    QTRY_VERIFY(remove() && remove()->isVisible());
    tap(sceneCenter(remove()));
    QTRY_COMPARE(planner->draftStops(), QList<QPointF>{initialStops.last()});
    QCOMPARE(planner->stops(), initialStops);
    QCOMPARE(planner->points(), routeBeforeEdit);
    QTRY_VERIFY(!sort->isEnabled());
    auto *cancel = sceneItem(window->contentItem(), QStringLiteral("cancelRouteStops"));
    QVERIFY(cancel);
    tap(sceneCenter(cancel));
    QTRY_VERIFY(!sceneItem(window->contentItem(), QStringLiteral("routeStopsPage")));
    QCOMPARE(planner->stops(), initialStops);
    QCOMPARE(planner->points(), routeBeforeEdit);
    tap(sceneCenter(stops));
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("routeStopsPage")));
    waitForLayers(window);
    auto *stopsPage = sceneItem(window->contentItem(), QStringLiteral("routeStopsPage"));
    auto *addStop = sceneItem(stopsPage, QStringLiteral("addRouteStop"));
    QVERIFY(addStop && addStop->isVisible());
    tap(sceneCenter(addStop));
    QQuickItem *searchPoint = nullptr;
    QTRY_VERIFY((searchPoint = sceneItem(window->contentItem(), QStringLiteral("routePointSearch")))
                && searchPoint->isVisible());
    tap(sceneCenter(searchPoint));
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("placeQuery")));
    waitForLayers(window);
    auto *query = sceneItem(window->contentItem(), QStringLiteral("placeQuery"));
    tap(sceneCenter(query));
    QTRY_VERIFY(query->hasActiveFocus());
    for (const auto key : {Qt::Key_5, Qt::Key_6, Qt::Key_Period, Qt::Key_9, Qt::Key_2, Qt::Key_5,
                           Qt::Key_Comma, Qt::Key_2, Qt::Key_4, Qt::Key_Period, Qt::Key_1,
                           Qt::Key_6, Qt::Key_6})
        QTest::keyClick(window, key);
    const auto result = [window] { return sceneItem(window->contentItem(), QStringLiteral("searchResult")); };
    QTRY_VERIFY(result() && result()->isVisible()
                && result()->property("placeDetail").toString() == QStringLiteral("Coordinates"));
    tap(sceneCenter(result()));
    QTRY_VERIFY(!sceneItem(window->contentItem(), QStringLiteral("placeQuery")));
    waitForLayers(window);
    const QPointF addedStop(24.166, 56.925);
    QTRY_COMPARE(planner->draftStops(), (QList<QPointF>{initialStops.first(), initialStops.last(), addedStop}));
    QCOMPARE(history.count(), 0);
    earlier = sceneItem(stopsPage, QStringLiteral("moveRouteStopUp2"));
    QVERIFY(earlier && earlier->isVisible());
    tap(sceneCenter(earlier));
    QTRY_COMPARE(planner->draftStops(), (QList<QPointF>{initialStops.first(), addedStop, initialStops.last()}));
    auto *removeLast = sceneItem(stopsPage, QStringLiteral("removeRouteStop2"));
    QVERIFY(removeLast && removeLast->isVisible());
    tap(sceneCenter(removeLast));
    const QList<QPointF> editedStops{initialStops.first(), addedStop};
    QTRY_COMPARE(planner->draftStops(), editedStops);
    QCOMPARE(planner->stops(), initialStops);
    QCOMPARE(planner->points(), routeBeforeEdit);
    saveScreenshot(window, QStringLiteral("phone-edited-route-stops.png"));
    auto *apply = sceneItem(window->contentItem(), QStringLiteral("applyRouteStops"));
    QVERIFY(apply);
    tap(sceneCenter(apply));
    QTRY_COMPARE(planner->stops(), editedStops);
    QTRY_VERIFY_WITH_TIMEOUT(planner->state() == RoutePlanner::Ready, 15000);
    QTRY_VERIFY(!sceneItem(window->contentItem(), QStringLiteral("routeStopsPage")));

    auto *guidance = sceneItem(window->contentItem(), QStringLiteral("startGuidance"));
    QVERIFY(guidance);
    tap(sceneCenter(guidance));
    QTRY_VERIFY(planner->guiding());
    QCOMPARE(source->starts, 1);
    source->report(planner->points().first(), 1);
    QTRY_VERIFY(planner->guidance() != QStringLiteral("Waiting for your location…"));
    auto *streetName = sceneItem(window->contentItem(), QStringLiteral("navigationStreetName"));
    QVERIFY(streetName);
    QTRY_VERIFY(streetName->isVisible());
    QVERIFY(!streetName->property("text").toString().isEmpty());
    QCOMPARE(streetName->property("text").toString(),
             planner->navigation().value(QStringLiteral("streetName")).toString());
    auto *next = sceneItem(window->contentItem(), QStringLiteral("nextNavigationTurn"));
    QVERIFY(next);
    QTRY_VERIFY(next->isVisible());
    auto *following = sceneItem(window->contentItem(), QStringLiteral("followingNavigationTurn"));
    QVERIFY(following);
    QTRY_VERIFY(following->isVisible());
    const auto *nextAccessible = QAccessible::queryAccessibleInterface(next);
    const auto *followingAccessible = QAccessible::queryAccessibleInterface(following);
    QVERIFY(nextAccessible && followingAccessible);
    QCOMPARE(nextAccessible->role(), QAccessible::Button);
    QCOMPARE(followingAccessible->role(), QAccessible::StaticText);
    const auto nextName = nextAccessible->text(QAccessible::Name);
    const auto followingName = followingAccessible->text(QAccessible::Name);
    QVERIFY(nextName.startsWith(QStringLiteral("Next maneuver: ")));
    QVERIFY(followingName.startsWith(QStringLiteral("Following maneuver: ")));
    QVERIFY(nextName.contains(next->property("instruction").toString()));
    QVERIFY(followingName.contains(following->property("instruction").toString()));
    QSignalSpy repeatSpeech(planner, &RoutePlanner::speak);
    QSignalSpy repeatCommands(planner, &RoutePlanner::speakCommands);
    QSignalSpy repeatRequested(next, SIGNAL(repeatRequested()));
    QVERIFY(repeatRequested.isValid());
    QVERIFY(!planner->voiceMuted());
    QVERIFY(planner->voiceProvider() != QStringLiteral("disabled"));
    // The navigation panel moves into place after guidance starts; derive the
    // touch point only after its entry transition has settled.
    QTest::qWait(500);
    saveScreenshot(window, QStringLiteral("phone-repeat-before-touch.png"));
    QVERIFY(QRect(QPoint(), window->size()).contains(sceneCenter(next)));
    tap(sceneCenter(next));
    QTRY_COMPARE(repeatRequested.count(), 1);
    QTRY_COMPARE(repeatSpeech.count() + repeatCommands.count(), 1);
    QTest::qWait(250);
    QCOMPARE(repeatSpeech.count() + repeatCommands.count(), 1);
    saveScreenshot(window, QStringLiteral("phone-repeat-after-first-touch.png"));
    tap(sceneCenter(next));
    QTRY_COMPARE(repeatRequested.count(), 2);
    QTRY_COMPARE(repeatSpeech.count() + repeatCommands.count(), 2);
    QTest::qWait(250);
    QCOMPARE(repeatSpeech.count() + repeatCommands.count(), 2);
    saveScreenshot(window, QStringLiteral("phone-repeat-after-second-touch.png"));
    auto *eta = sceneItem(window->contentItem(), QStringLiteral("navigationTime"));
    QVERIFY(eta);
    QTRY_VERIFY(eta->isVisible());
    QCOMPARE(sceneItem(window->contentItem(), QStringLiteral("navigationSpeed"))->property("text").toString(),
             QStringLiteral("9 km/h"));
    profiles.setSpeedUnit(UnitFormatter::MilesPerHour);
    QTRY_COMPARE(sceneItem(window->contentItem(), QStringLiteral("navigationSpeed"))->property("text").toString(),
                 QStringLiteral("6 mph"));
    profiles.setSpeedUnit(UnitFormatter::KilometersPerHour);
    QVERIFY(!window->grabWindow().isNull());
    saveScreenshot(window, QStringLiteral("phone-guidance.png"));
    QVERIFY(planner->showArrivalTime());
    tap(sceneCenter(eta));
    QTRY_VERIFY(!planner->showArrivalTime());
    QTRY_VERIFY(eta->property("text").toString().endsWith(QStringLiteral("min")));
    tap(sceneCenter(eta));
    QTRY_VERIFY(planner->showArrivalTime());
    QVERIFY(profiles.moveWidget(QStringLiteral("followingTurn"), -1));
    QTRY_VERIFY(following->y() < next->y());
    QVERIFY(profiles.setWidgetVisible(QStringLiteral("followingTurn"), false));
    QTRY_VERIFY(!following->isVisible());
    profiles.resetWidgets();
    QTRY_VERIFY(following->isVisible() && following->y() > next->y());
    auto *voice = sceneItem(window->contentItem(), QStringLiteral("routeVoice"));
    QVERIFY(voice && voice->isVisible());
    tap(sceneCenter(voice));
    QTRY_VERIFY(planner->voiceMuted());
    QCOMPARE(voice->property("text").toString(), QStringLiteral("Unmute"));
    tap(sceneCenter(voice));
    QTRY_VERIFY(!planner->voiceMuted());
    guidance = sceneItem(window->contentItem(), QStringLiteral("startGuidance"));
    QVERIFY(guidance && guidance->isVisible());
    tap(sceneCenter(guidance));
    QTRY_VERIFY(!planner->guiding());
    QTRY_VERIFY(!streetName->isVisible());
    QVERIFY(planner->guidance().isEmpty());

    auto *directions = sceneItem(window->contentItem(), QStringLiteral("routeDirections"));
    QVERIFY(directions);
    tap(sceneCenter(directions));
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("routeDirectionsPage")));
    waitForLayers(window);
    saveScreenshot(window, QStringLiteral("phone-directions.png"));

    const auto firstStep = planner->steps().first().toMap();
    QVERIFY(firstStep.value(QStringLiteral("duration")).toDouble() > 0);
    QVERIFY(!firstStep.value(QStringLiteral("description")).toString().isEmpty());
    const auto *description = sceneItem(window->contentItem(), QStringLiteral("routeDirectionDescription-0"));
    QVERIFY(description && description->isVisible());
    QCOMPARE(description->property("text").toString(), firstStep.value(QStringLiteral("description")).toString());
    QVERIFY(firstStep.value(QStringLiteral("caption")).toString().contains(
        firstStep.value(QStringLiteral("description")).toString().section(QStringLiteral(" · "), -1)));
    const auto firstLocation = firstStep.value(QStringLiteral("location")).toPointF();
    map->showLinkedPlace(end, 10);
    QTRY_VERIFY(qAbs(map->zoom() - 10) < 0.1);
    const auto firstDirection = [window] {
        return sceneItem(window->contentItem(), QStringLiteral("routeDirectionRow-0"));
    };
    QTRY_VERIFY(firstDirection() && firstDirection()->isVisible());
    tap(sceneCenter(firstDirection()));
    waitForLayers(window);
    QTRY_VERIFY(!sceneItem(window->contentItem(), QStringLiteral("routeDirectionsPage")));
    QTRY_VERIFY(QLineF(map->center(), firstLocation).length() < 0.00001);
    QVERIFY(qAbs(map->zoom() - 10) < 0.1);
    saveScreenshot(window, QStringLiteral("phone-direction-on-map.png"));

    QTRY_VERIFY(directions->isVisible());
    QVERIFY(!window->grabWindow().isNull());
    tap(sceneCenter(directions));
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("routeDirectionsPage")));
    waitForLayers(window);
    map->showLinkedPlace(end, 17);
    QTRY_VERIFY(qAbs(map->zoom() - 17) < 0.1);
    QTRY_VERIFY(firstDirection() && firstDirection()->isVisible());
    tap(sceneCenter(firstDirection()));
    waitForLayers(window);
    QTRY_VERIFY(!sceneItem(window->contentItem(), QStringLiteral("routeDirectionsPage")));
    QTRY_VERIFY(QLineF(map->center(), firstLocation).length() < 0.00001);
    QVERIFY(qAbs(map->zoom() - 17) < 0.1);
    QTRY_VERIFY(directions->isVisible());
    tap(sceneCenter(directions));
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("routeDirectionsPage")));
    waitForLayers(window);
    auto *exportAction = window->findChild<QObject *>(QStringLiteral("exportDirectionsAction"));
    auto *exportPicker = window->findChild<QObject *>(QStringLiteral("directionsExport"));
    QVERIFY(exportAction && exportPicker);
    QVERIFY(QMetaObject::invokeMethod(exportAction, "trigger"));
    QTRY_VERIFY(exportPicker->property("visible").toBool());
    QVERIFY(QMetaObject::invokeMethod(exportPicker, "reject"));
    QTRY_VERIFY(!exportPicker->property("visible").toBool());

    QFile pdf(directory.filePath(QStringLiteral("Riga ride.pdf")));
    QVERIFY(!planner->exportDirections(QUrl(QStringLiteral("https://example.invalid/route.pdf"))));
    QVERIFY(!planner->exportDirections(QUrl::fromLocalFile(directory.path())));
    QVERIFY(planner->exportDirections(QUrl::fromLocalFile(pdf.fileName())));
    QVERIFY(pdf.open(QIODevice::ReadOnly));
    const auto pdfBytes = pdf.readAll();
    QVERIFY(pdfBytes.startsWith("%PDF-"));
    QVERIFY(pdfBytes.trimmed().endsWith("%%EOF"));
    auto *saveAction = window->findChild<QObject *>(QStringLiteral("saveRouteAction"));
    QVERIFY(saveAction);
    QVERIFY(QMetaObject::invokeMethod(saveAction, "trigger"));
    const auto item = [window](const QString &name) { return sceneItem(window->contentItem(), name); };
    auto *name = item(QStringLiteral("routeTrackName"));
    QVERIFY(name);
    QTRY_VERIFY(name->isVisible());
    QVERIFY(!name->property("text").toString().isEmpty());
    name->setProperty("text", QStringLiteral("Riga ride"));

    auto *show = item(QStringLiteral("showSavedRoute"));
    QVERIFY(show);
    QVERIFY(show->property("checked").toBool());
    tap(sceneCenter(show));
    QTRY_VERIFY(!show->property("checked").toBool());
    saveScreenshot(window, QStringLiteral("phone-save-route.png"));
    auto *save = item(QStringLiteral("saveRouteButton"));
    QVERIFY(save);
    tap(sceneCenter(save));
    QTRY_COMPARE(tracks.rowCount(), 1);
    QTRY_VERIFY(!name->isVisible());
    QVERIFY(tracks.visibleSegments().isEmpty());

    const auto path = directory.filePath(QStringLiteral("Riga ride.gpx"));
    const auto document = OsmAnd::GpxDocument::loadFrom(path);
    QVERIFY(document);
    QCOMPARE(document->creator, QStringLiteral("OsmAndRouterV2"));
    QCOMPARE(document->tracks.size(), 1);
    QCOMPARE(document->tracks.first()->name, QStringLiteral("Riga ride"));
    QCOMPARE(document->points.size(), editedStops.size() + 1);
    for (qsizetype i = 0; i < editedStops.size(); ++i) {
        const auto stop = document->points.at(i)->position;
        QVERIFY(QLineF(QPointF(stop.longitude, stop.latitude), editedStops.at(i)).length() < 0.00001);
    }
    const auto destination = document->points.last()->position;
    QVERIFY(QLineF(QPointF(destination.longitude, destination.latitude), end).length() < 0.00001);
    for (const auto &segment : document->tracks.first()->segments) {
        QVERIFY(!segment->routeTypes.isEmpty());
        QVERIFY(!segment->routeSegments.isEmpty());
        int pointIndex = 0;
        for (const auto &bundle : segment->routeSegments) {
            QCOMPARE(bundle->startTrackPointIndex.toInt(), pointIndex);
            QVERIFY(bundle->length.toInt() > 0);
            pointIndex += bundle->length.toInt() - 1;
        }
        QCOMPARE(pointIndex + 1, segment->points.size());
    }
    const auto savedRoute = RouteProvider::followTrack({document, 0}, {}, QStringLiteral("car"));
    QVERIFY2(savedRoute.error.isEmpty(), qPrintable(savedRoute.error));
    QVERIFY(savedRoute.duration > 0);
    QVERIFY(!savedRoute.steps.isEmpty());
    for (const auto &step : savedRoute.steps)
        QCOMPARE(savedRoute.points.at(step.pointIndex), step.location);

    QVERIFY(!planner->saveTrack(&tracks, QStringLiteral("../escape"), true));
    QVERIFY(!planner->saveTrack(&tracks, QStringLiteral("Riga ride"), true));
    QCOMPARE(tracks.rowCount(), 1);
    QVERIFY(Tracks(directory.path()).visibleSegments().isEmpty());

    auto *tracksAction = window->findChild<QObject *>(QStringLiteral("tracksAction"));
    QVERIFY(tracksAction);
    QVERIFY(QMetaObject::invokeMethod(tracksAction, "trigger"));
    QTRY_VERIFY(item(QStringLiteral("trackEntry")));
    waitForLayers(window);
    auto *entry = item(QStringLiteral("trackEntry"));
    tap(entry->mapToScene(QPointF(40, entry->height() / 2)).toPoint());
    QTRY_VERIFY(item(QStringLiteral("trackOverviewPage")));
    waitForLayers(window);
    auto *duration = item(QStringLiteral("trackDuration"));
    QVERIFY(duration && duration->isVisible());
    QVERIFY(tracks.overview(0).value(QStringLiteral("duration")).toDouble() > 0);
    QCOMPARE(tracks.overview(0).value(QStringLiteral("waypoints")).toList().size(), editedStops.size() + 1);
    saveScreenshot(window, QStringLiteral("phone-track-overview.png"));
    auto *showTrack = item(QStringLiteral("showTrackOnMap"));
    QVERIFY(showTrack && showTrack->isVisible());
    tap(sceneCenter(showTrack));
    QTRY_VERIFY(!tracks.visibleSegments().isEmpty());
    const auto center = tracks.bounds(0).center();
    QTRY_VERIFY(QLineF(map->center(), QPointF(center.longitude(), center.latitude())).length() < 0.0001);
    QTRY_VERIFY(!item(QStringLiteral("trackOverviewPage")));
    QVERIFY(!Tracks(directory.path()).visibleSegments().isEmpty());
}
