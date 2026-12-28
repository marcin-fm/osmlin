#include <OsmAndCore/QtExtensions.h>
#include <OsmAndCore/GpxDocument.h>
#include "MapViewTest.h"
#include "mapview/TestSupport.h"
#include "routing/RouteProvider.h"

#include <QFile>
#include <QtTest>

using namespace MapViewTestSupport;

void MapViewTest::rejectsInvalidMeasurementProviderRequests()
{
    const QPointF start(24.159547, 56.92607);
    const QPointF finish(24.169659, 56.923128);
    const auto fixture = testMap();
    QVERIFY2(QFile::exists(fixture.toLocalFile()), qPrintable(fixture.toLocalFile()));
    const auto cancelledSnap = std::make_shared<RouteProvider::ApproximationProgress>();
    cancelledSnap->cancelled.store(true);
    const auto cancelledLeg = RouteProvider::snapMeasurementLeg({fixture}, start, finish,
                                                                 QStringLiteral("car"), {}, cancelledSnap);
    QVERIFY(!cancelledLeg.error.isEmpty());
    QVERIFY(!cancelledLeg.geometry);
    const QList<QPointF> observed{start, {24.164, 56.925}, finish};
    const auto unavailable = RouteProvider::approximateTrack({}, observed, QStringLiteral("car"), 50, {});
    QVERIFY(!unavailable.error.isEmpty());
    const auto cancelled = std::make_shared<RouteProvider::ApproximationProgress>();
    cancelled->cancelled.store(true);
    const auto cancelledResult = RouteProvider::approximateTrack({fixture}, observed, QStringLiteral("car"), 50, {}, cancelled);
    QVERIFY(!cancelledResult.error.isEmpty());
    QVERIFY(cancelledResult.points.isEmpty());
    const auto invalidDistance = RouteProvider::approximateTrack({fixture}, observed, QStringLiteral("car"), -1, {});
    QVERIFY(!invalidDistance.error.isEmpty());
    const auto uncovered = RouteProvider::approximateTrack({fixture},
        {{0.0, 0.0}, {0.01, 0.01}}, QStringLiteral("car"), 50, {});
    QVERIFY(!uncovered.error.isEmpty());
    QVERIFY(uncovered.approximationUnmatched);
    QVERIFY(!unavailable.approximationUnmatched);
    QVERIFY(!cancelledResult.approximationUnmatched);
}

static void checkMeasurementExport(const QList<QPointF> &points, const RouteProvider::Route &expected,
                                   const RouteProvider::Route &worker)
{
    QVERIFY2(worker.error.isEmpty(), qPrintable(worker.error));
    QVERIFY(worker.geometry);
    QCOMPARE(worker.points, expected.points);
    QCOMPARE(worker.distance, expected.distance);
    QCOMPARE(worker.approximationIndices, expected.approximationIndices);
    const auto exportTrack = [&](const RouteProvider::Route &leg) {
        return RouteProvider::exportMeasurement({points.first(), points.last()}, {QStringLiteral("car"), QString()},
                                                {leg}, QDateTime::fromMSecsSinceEpoch(1700000000000, Qt::UTC));
    };
    const auto local = exportTrack(expected);
    const auto remote = exportTrack(worker);
    QVERIFY(local && remote);
    QCOMPARE(remote->tracks.size(), 1);
    QCOMPARE(local->tracks.size(), 1);
    const auto &a = remote->tracks.first()->segments.first();
    const auto &b = local->tracks.first()->segments.first();
    QVERIFY(!b->routeSegments.isEmpty());
    QCOMPARE(a->points.size(), b->points.size());
    for (qsizetype i = 0; i < a->points.size(); ++i) {
        QCOMPARE(a->points.at(i)->position.latitude, b->points.at(i)->position.latitude);
        QCOMPARE(a->points.at(i)->position.longitude, b->points.at(i)->position.longitude);
        QCOMPARE(a->points.at(i)->timestamp, b->points.at(i)->timestamp);
        QCOMPARE(a->points.at(i)->speed, b->points.at(i)->speed);
    }
    QCOMPARE(a->extensions.size(), b->extensions.size());
    for (qsizetype i = 0; i < a->extensions.size(); ++i) {
        const auto &x = a->extensions.at(i)->subextensions;
        const auto &y = b->extensions.at(i)->subextensions;
        QCOMPARE(x.size(), y.size());
        for (qsizetype j = 0; j < x.size(); ++j)
            QCOMPARE(x.at(j)->attributes, y.at(j)->attributes);
    }
}

void MapViewTest::approximatesMeasurementProviderGeometry()
{
    const QPointF start(24.159547, 56.92607);
    const QPointF finish(24.169659, 56.923128);
    const auto fixture = testMap();
    QVERIFY2(QFile::exists(fixture.toLocalFile()), qPrintable(fixture.toLocalFile()));
    const QList<QPointF> observed{start, {24.164, 56.925}, finish};
    const auto matched = RouteProvider::approximateTrack({fixture}, observed, QStringLiteral("car"), 100, {});
    QVERIFY2(matched.error.isEmpty(), qPrintable(matched.error));
    QVERIFY(matched.geometry);
    QVERIFY(matched.points.size() > 2);
    QCOMPARE(matched.approximationIndices.size(), observed.size());
    QCOMPARE(matched.approximationIndices.first(), 0);
    const auto progress = std::make_shared<RouteProvider::ApproximationProgress>();
    const auto worker = RouteProvider::approximateTrack({fixture}, observed, QStringLiteral("car"), 100, {}, progress);
    checkMeasurementExport(observed, matched, worker);
    const auto leg = RouteProvider::snapMeasurementLeg({fixture}, start, finish, QStringLiteral("car"), {});
    QVERIFY2(leg.error.isEmpty(), qPrintable(leg.error));
    checkMeasurementExport(observed, leg, RouteProvider::snapMeasurementLeg(
        {fixture}, start, finish, QStringLiteral("car"), {}, progress));
    QList<QPointF> dense;
    for (int i = 0; i <= 1000; ++i)
        dense.append(start + (finish - start) * (i / 1000.0));
    const auto denseMatch = RouteProvider::approximateTrack({fixture}, dense, QStringLiteral("car"), 100, {});
    QVERIFY2(denseMatch.error.isEmpty(), qPrintable(denseMatch.error));
    QCOMPARE(denseMatch.approximationIndices.size(), dense.size());
    for (qsizetype i = 1; i < denseMatch.approximationIndices.size(); ++i)
        QVERIFY(denseMatch.approximationIndices.at(i) >= denseMatch.approximationIndices.at(i - 1));
}
