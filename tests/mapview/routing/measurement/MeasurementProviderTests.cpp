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
    QList<QPointF> dense;
    for (int i = 0; i <= 1000; ++i)
        dense.append(start + (finish - start) * (i / 1000.0));
    const auto denseMatch = RouteProvider::approximateTrack({fixture}, dense, QStringLiteral("car"), 100, {});
    QVERIFY2(denseMatch.error.isEmpty(), qPrintable(denseMatch.error));
    QCOMPARE(denseMatch.approximationIndices.size(), dense.size());
    for (qsizetype i = 1; i < denseMatch.approximationIndices.size(); ++i)
        QVERIFY(denseMatch.approximationIndices.at(i) >= denseMatch.approximationIndices.at(i - 1));
}
