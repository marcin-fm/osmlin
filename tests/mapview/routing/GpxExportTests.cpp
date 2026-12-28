#include <OsmAndCore/QtExtensions.h>

#include "MapViewTest.h"
#include "TrackTargetTest.h"
#include "routing/RouteProvider.h"

#include <OsmAndCore/GpxDocument.h>
#include <QDateTime>
#include <QUrl>
#include <QtTest>

static void selectsGpxSegmentsAcrossTracks()
{
    using Document = OsmAnd::GpxDocument;
    auto document = std::make_shared<Document>();
    for (const QList<QPointF> points : {QList<QPointF>{{0, 0}, {0.001, 0}},
                                       QList<QPointF>{{0.002, 0}, {0.003, 0}}}) {
        auto track = std::make_shared<Document::Track>();
        auto segment = std::make_shared<Document::TrkSegment>();
        for (const auto &coordinate : points) {
            auto point = std::make_shared<Document::WptPt>();
            point->position = {coordinate.y(), coordinate.x()};
            segment->points.append(point);
        }
        track->segments.append(segment);
        document->tracks.append(track);
    }
    RouteProvider::TrackSelection selection{document, 1};
    RouteProvider::TrackApproach approach;
    approach.fromBeginning = true;
    approach.routeConnections = false;
    QVERIFY(RouteProvider::hasNavigableTrackSelection(selection));
    QCOMPARE(RouteProvider::followTrack(selection, {}, QStringLiteral("car"), approach).points,
             (QList<QPointF>{{0.002, 0}, {0.003, 0}}));
    selection.reverse = true;
    QCOMPARE(RouteProvider::followTrack(selection, {}, QStringLiteral("car"), approach).points,
             (QList<QPointF>{{0.003, 0}, {0.002, 0}}));
    selection.route = 0;
    QVERIFY(!RouteProvider::hasNavigableTrackSelection(selection));
    QVERIFY(!RouteProvider::followTrack(selection, {}, QStringLiteral("car"), approach).error.isEmpty());
}

static void compareExport(const std::shared_ptr<OsmAnd::GpxDocument> &actual,
                          const std::shared_ptr<OsmAnd::GpxDocument> &expected)
{
    QVERIFY(actual);
    QVERIFY(expected);
    QCOMPARE(actual->creator, expected->creator);
    QCOMPARE(actual->points.size(), expected->points.size());
    for (qsizetype i = 0; i < actual->points.size(); ++i) {
        const auto &a = actual->points.at(i);
        const auto &e = expected->points.at(i);
        QVERIFY(a);
        QVERIFY(e);
        QCOMPARE(a->position.latitude, e->position.latitude);
        QCOMPARE(a->position.longitude, e->position.longitude);
        QCOMPARE(a->name, e->name);
        QCOMPARE(a->description, e->description);
    }
    QCOMPARE(actual->tracks.size(), expected->tracks.size());
    for (qsizetype i = 0; i < actual->tracks.size(); ++i) {
        const auto &a = actual->tracks.at(i);
        const auto &e = expected->tracks.at(i);
        QCOMPARE(a->segments.size(), e->segments.size());
        for (qsizetype j = 0; j < a->segments.size(); ++j) {
            const auto &ap = a->segments.at(j)->points;
            const auto &ep = e->segments.at(j)->points;
            QCOMPARE(ap.size(), ep.size());
            for (qsizetype k = 0; k < ap.size(); ++k) {
                QCOMPARE(ap.at(k)->position.latitude, ep.at(k)->position.latitude);
                QCOMPARE(ap.at(k)->position.longitude, ep.at(k)->position.longitude);
                QCOMPARE(ap.at(k)->name, ep.at(k)->name);
                QCOMPARE(ap.at(k)->description, ep.at(k)->description);
            }
        }
    }
}

static void checkDefault(const RouteProvider::TrackSelection &selected, const QList<QUrl> &maps,
                         const RouteProvider::TrackApproach &position, const QPointF &destination,
                         bool requireExport = true)
{
    const auto expected = RouteProvider::followTrack(selected, maps, QStringLiteral("car"), position);
    const auto actual = RouteProvider::followTrackWithTargets(
        selected, maps, QStringLiteral("car"), position, {}, destination, {});
    if (requireExport) {
        QVERIFY2(expected.error.isEmpty(), qPrintable(expected.error));
        QVERIFY(expected.gpx);
    }
    QCOMPARE(actual.error, expected.error);
    QCOMPARE(actual.points, expected.points);
    QCOMPARE(actual.stopIndices, expected.stopIndices);
    if (expected.gpx)
        compareExport(actual.gpx, expected.gpx);
    else
        QVERIFY(!actual.gpx);
}

struct ExportRoute {
    const QPointF start{24.159547, 56.92607};
    const QPointF end{24.169659, 56.923128};
    const QUrl fixture = QUrl::fromLocalFile(QStringLiteral(OSMLIN_TEST_MAP));
    QPointF middle;

    void calculate()
    {
        const auto base = RouteProvider::calculate({fixture}, start, end, QStringLiteral("car"));
        QVERIFY2(base.error.isEmpty(), qPrintable(base.error));
        QVERIFY(base.points.size() > 2);
        middle = base.points.at(base.points.size() / 2);
    }
};

void MapViewTest::preservesGpxRouteExport()
{
    selectsGpxSegmentsAcrossTracks();
    ExportRoute routeData;
    routeData.calculate();
    if (QTest::currentTestFailed())
        return;
    const auto &[start, end, fixture, middle] = routeData;
    const QPointF offRoute(middle.x(), middle.y() + 0.02);
    auto document = std::make_shared<OsmAnd::GpxDocument>();
    auto route = std::make_shared<OsmAnd::GpxDocument::Route>();
    for (const auto &coordinate : {start, middle, end}) {
        auto point = std::make_shared<OsmAnd::GpxDocument::WptPt>();
        point->position = {coordinate.y(), coordinate.x()};
        route->points.append(point);
    }
    document->routes.append(route);
    RouteProvider::TrackSelection selection{document};
    selection.connectRoutePointsStraight = true;
    RouteProvider::TrackApproach approach;
    approach.position = {{start.y(), start.x()}, QDateTime::currentDateTimeUtc()};
    checkDefault(selection, QList<QUrl>{}, approach, end);
    auto roadSelection = selection;
    roadSelection.connectRoutePointsStraight = false;
    checkDefault(roadSelection, QList<QUrl>{fixture}, approach, end);
    auto reversed = selection;
    reversed.reverse = true;
    RouteProvider::TrackApproach reverseApproach;
    reverseApproach.position = {{end.y(), end.x()}, QDateTime::currentDateTimeUtc()};
    reverseApproach.fromBeginning = true;
    checkDefault(reversed, QList<QUrl>{}, reverseApproach, start);
    reverseApproach.fromBeginning = false;
    reverseApproach.position = {{start.y(), start.x()}, QDateTime::currentDateTimeUtc()};
    checkDefault(reversed, QList<QUrl>{}, reverseApproach, start, false);
    const auto changed = RouteProvider::followTrackWithTargets(
        selection, {}, QStringLiteral("car"), approach, {}, middle, {});
    QCOMPARE(changed.points, (QList<QPointF>{start, middle, end, middle}));
    QVERIFY(!changed.gpx);
    reverseApproach.fromBeginning = true;
    reverseApproach.position = {{end.y(), end.x()}, QDateTime::currentDateTimeUtc()};
    const auto reverseChanged = RouteProvider::followTrackWithTargets(
        reversed, {}, QStringLiteral("car"), reverseApproach, {}, middle, {});
    QCOMPARE(reverseChanged.points, (QList<QPointF>{end, middle, start, middle}));
    QVERIFY(!reverseChanged.gpx);
    const auto duplicateStops = RouteProvider::followTrackWithTargets(
        selection, {}, QStringLiteral("car"), approach, {}, end, {start, start, offRoute, offRoute, end});
    QCOMPARE(duplicateStops.points, (QList<QPointF>{start, offRoute, end}));
    QCOMPARE(duplicateStops.stopIndices, (QList<qsizetype>{0, 0, 1, 1, 2}));
    QVERIFY(!duplicateStops.gpx);
}

void TrackTargetTest::exportsLoopUntilDestinationChanges()
{
    ExportRoute routeData;
    routeData.calculate();
    if (QTest::currentTestFailed())
        return;
    const auto &[start, end, fixture, middle] = routeData;
    RouteProvider::TrackApproach approach;
    approach.position = {{start.y(), start.x()}, QDateTime::currentDateTimeUtc()};
    auto loopDocument = std::make_shared<OsmAnd::GpxDocument>();
    auto loopRoute = std::make_shared<OsmAnd::GpxDocument::Route>();
    for (const auto &coordinate : {start, middle, end, middle}) {
        auto point = std::make_shared<OsmAnd::GpxDocument::WptPt>();
        point->position = {coordinate.y(), coordinate.x()};
        loopRoute->points.append(point);
    }
    loopDocument->routes.append(loopRoute);
    RouteProvider::TrackSelection loop{loopDocument};
    loop.connectRoutePointsStraight = true;
    checkDefault(loop, QList<QUrl>{}, approach, middle);
    const auto loopChanged = RouteProvider::followTrackWithTargets(
        loop, {}, QStringLiteral("car"), approach, {}, end, {});
    QCOMPARE(loopChanged.points, (QList<QPointF>{start, middle, end, middle, end}));
    QVERIFY(!loopChanged.gpx);
}
