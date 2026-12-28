#include <OsmAndCore/QtExtensions.h>

#include "MapViewTest.h"
#include "mapview/CheckedTouch.h"
#include "mapview/TestSupport.h"
#include "mapview/MainWindow.h"
#include "map/MapView.h"
#include "tracks/Tracks.h"
#include "routing/measurement/MeasureRoute.h"
#include "routing/RouteGeometry.h"
#include "settings/ApplicationProfiles.h"

#include <QAccessible>
#include <QBuffer>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QSettings>
#include <QTemporaryDir>
#include <QTimeZone>
#include <QtMath>
#include <QtTest>

#include <OsmAndCore/GpxDocument.h>
#include <OsmAndCore/Utilities.h>
#include <routePlannerFrontEnd.h>
#include <algorithm>
#include <cmath>
#include <limits>

using namespace MapViewTestSupport;

static void verifyMixedLegs(const QUrl &fixture, const QPointF &a, const QPointF &b,
                            const QPointF &c, const QVariantList &after)
{
    const auto carFirst = RouteProvider::snapMeasurementLeg({fixture}, a, b, QStringLiteral("car"), {}, {});
    const auto bicycle = RouteProvider::snapMeasurementLeg({fixture}, b, c, QStringLiteral("bicycle"), {}, {});
    const auto carSecond = RouteProvider::snapMeasurementLeg({fixture}, a, b, QStringLiteral("car"), {}, {});
    for (const auto *leg : {&carFirst, &bicycle, &carSecond}) {
        QVERIFY2(leg->error.isEmpty(), qPrintable(leg->error));
        QVERIFY(leg->points.size() > 2);
    }
    QList<QPointF> expectedFirst = carFirst.points;
    for (const auto &point : bicycle.points)
        if (expectedFirst.isEmpty() || expectedFirst.last() != point)
            expectedFirst.append(point);
    QVariantList expectedFirstVariant, expectedSecondVariant;
    for (const auto &point : expectedFirst)
        expectedFirstVariant.append(point);
    for (const auto &point : carSecond.points)
        expectedSecondVariant.append(point);
    QCOMPARE(after.at(0).toList(), expectedFirstVariant);
    QCOMPARE(after.at(1).toList(), expectedSecondVariant);
}

void MapViewTest::recalculatesMixedMeasurementSegments()
{
    const auto fixture = testMap();
    QVERIFY2(QFile::exists(fixture.toLocalFile()), qPrintable(fixture.toLocalFile()));
    const QPointF a(24.159547, 56.92607);
    const QPointF b(24.164, 56.925);
    const QPointF c(24.169659, 56.923128);
    MeasureRoute source;
    for (const auto &point : {a, b, c, a, b})
        QVERIFY(source.append(point));
    QVERIFY(source.editPoint(2, MeasureRoute::SplitAfter));
    source.setSelectedIndex(0);
    QVERIFY(source.setRoutingProfile(QStringLiteral("car"), MeasureRoute::OutgoingLeg));
    source.setSelectedIndex(1);
    QVERIFY(source.setRoutingProfile(QStringLiteral("bicycle"), MeasureRoute::OutgoingLeg));
    source.setSelectedIndex(3);
    QVERIFY(source.setRoutingProfile(QStringLiteral("car"), MeasureRoute::OutgoingLeg));
    source.setRoutingMaps({fixture});
    QTRY_VERIFY_WITH_TIMEOUT(!source.calculating(), 30000);
    QVERIFY2(source.routingError().isEmpty(), qPrintable(source.routingError()));
    const auto initial = source.toGpx();
    QVERIFY(initial);
    QCOMPARE(initial->tracks.first()->segments.size(), 2);
    QCOMPARE(initial->routes.size(), 2);

    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    Tracks tracks(directory.path());
    QVERIFY2(tracks.saveRoute(*initial, QStringLiteral("Mixed before"), true), qPrintable(tracks.error()));
    const auto input = tracks.document(0);
    QVERIFY(input);
    MeasureRoute route;
    route.setRoutingMaps({fixture});
    QVERIFY(route.load(*input));
    QTRY_VERIFY_WITH_TIMEOUT(!route.calculating(), 30000);
    QVERIFY2(route.routingError().isEmpty(), qPrintable(route.routingError()));
    const auto points = route.points();
    const auto before = route.paths();
    QCOMPARE(before.size(), 2);
    QVERIFY(route.recalculateAll());
    QTRY_VERIFY_WITH_TIMEOUT(!route.calculating(), 30000);
    QVERIFY2(route.recalculationError().isEmpty(), qPrintable(route.recalculationError()));
    QVERIFY2(route.routingError().isEmpty(), qPrintable(route.routingError()));
    QCOMPARE(route.points(), points);
    const auto after = route.paths();
    QCOMPARE(after.size(), 2);
    QVERIFY(after.at(0).toList().size() > 3);
    QVERIFY(after.at(1).toList().size() > 2);
    // Compare each segment with independent native routes for its own legs;
    // in particular, no route may bridge c to a across the GPX gap.
    verifyMixedLegs(fixture, a, b, c, after);
    if (QTest::currentTestFailed())
        return;
    const auto result = route.toGpx();
    QVERIFY(result);
    QCOMPARE(result->tracks.first()->segments.size(), 2);
    QCOMPARE(result->routes.size(), 2);
    QCOMPARE(result->routes.at(0)->points.size(), 3);
    QCOMPARE(result->routes.at(1)->points.size(), 2);
    QCOMPARE(result->routes.at(0)->points.at(0)->getValues().value(QStringLiteral("profile")).toString(),
             QStringLiteral("car"));
    QCOMPARE(result->routes.at(0)->points.at(1)->getValues().value(QStringLiteral("profile")).toString(),
             QStringLiteral("bicycle"));
    QCOMPARE(result->routes.at(1)->points.at(0)->getValues().value(QStringLiteral("profile")).toString(),
             QStringLiteral("car"));
    for (const auto &segment : result->tracks.first()->segments)
        QVERIFY(!segment->routeSegments.isEmpty());
    const QTemporaryDir resultDirectory;
    QVERIFY(resultDirectory.isValid());
    Tracks resultTracks(resultDirectory.path());
    QVERIFY2(resultTracks.saveRoute(*result, QStringLiteral("Mixed after"), true), qPrintable(resultTracks.error()));
    const auto saved = resultTracks.document(0);
    QVERIFY(saved);
    MeasureRoute reopened;
    QVERIFY(reopened.load(*saved));
    QCOMPARE(reopened.points(), points);
    const auto reopenedPaths = reopened.paths();
    QCOMPARE(reopenedPaths.size(), after.size());
    constexpr double coordinateTolerance = 5.00001e-8;
    for (qsizetype i = 0; i < after.size(); ++i) {
        const auto actual = reopenedPaths.at(i).toList();
        const auto expected = after.at(i).toList();
        QCOMPARE(actual.size(), expected.size());
        for (qsizetype j = 0; j < expected.size(); ++j) {
            const auto actualPoint = actual.at(j).toPointF();
            const auto expectedPoint = expected.at(j).toPointF();
            QVERIFY(qAbs(actualPoint.x() - expectedPoint.x()) <= coordinateTolerance);
            QVERIFY(qAbs(actualPoint.y() - expectedPoint.y()) <= coordinateTolerance);
        }
    }
    const auto roundTrip = reopened.toGpx();
    QVERIFY(roundTrip);
    QCOMPARE(roundTrip->tracks.first()->segments.size(), 2);
    QCOMPARE(roundTrip->routes.size(), 2);
    QCOMPARE(roundTrip->routes.at(0)->points.size(), 3);
    QCOMPARE(roundTrip->routes.at(1)->points.size(), 2);
    QCOMPARE(roundTrip->routes.at(0)->points.at(0)->getValues().value(QStringLiteral("profile")).toString(),
             QStringLiteral("car"));
    QCOMPARE(roundTrip->routes.at(0)->points.at(1)->getValues().value(QStringLiteral("profile")).toString(),
             QStringLiteral("bicycle"));
    QCOMPARE(roundTrip->routes.at(1)->points.at(0)->getValues().value(QStringLiteral("profile")).toString(),
             QStringLiteral("car"));
    for (const auto &segment : roundTrip->tracks.first()->segments)
        QVERIFY(!segment->routeSegments.isEmpty());
    QVERIFY(route.undo());
    QCOMPARE(route.paths(), before);
    QVERIFY(route.redo());
    QTRY_VERIFY_WITH_TIMEOUT(!route.calculating(), 30000);
    QVERIFY2(route.routingError().isEmpty(), qPrintable(route.routingError()));
    QCOMPARE(route.paths(), after);
}

void MapViewTest::reversesMixedMeasurementGeometry()
{
    const auto fixture = testMap();
    QVERIFY2(QFile::exists(fixture.toLocalFile()), qPrintable(fixture.toLocalFile()));
    const QPointF a(24.159547, 56.92607);
    const QPointF b(24.164, 56.925);
    const QPointF c(24.169659, 56.923128);
    MeasureRoute route;
    for (const auto &point : {a, b, c})
        QVERIFY(route.append(point));
    route.setSelectedIndex(0);
    QVERIFY(route.setRoutingProfile(QStringLiteral("car"), MeasureRoute::OutgoingLeg));
    route.setSelectedIndex(1);
    QVERIFY(route.setRoutingProfile(QStringLiteral("bicycle"), MeasureRoute::OutgoingLeg));
    route.setRoutingMaps({fixture});
    QTRY_VERIFY_WITH_TIMEOUT(!route.calculating(), 30000);
    QVERIFY2(route.routingError().isEmpty(), qPrintable(route.routingError()));
    const auto forward = route.paths();

    QVERIFY(route.reverse());
    QTRY_VERIFY_WITH_TIMEOUT(!route.calculating(), 30000);
    QVERIFY2(route.routingError().isEmpty(), qPrintable(route.routingError()));
    const auto bicycle = RouteProvider::snapMeasurementLeg({fixture}, c, b, QStringLiteral("bicycle"), {}, {});
    const auto car = RouteProvider::snapMeasurementLeg({fixture}, b, a, QStringLiteral("car"), {}, {});
    for (const auto *leg : {&bicycle, &car}) {
        QVERIFY2(leg->error.isEmpty(), qPrintable(leg->error));
        QVERIFY(leg->points.size() > 2);
    }
    QList<QPointF> expected = bicycle.points;
    for (const auto &point : car.points)
        if (expected.last() != point)
            expected.append(point);
    QVariantList expectedPath;
    for (const auto &point : expected)
        expectedPath.append(point);
    const auto reversed = route.paths();
    QCOMPARE(reversed.size(), 1);
    QCOMPARE(reversed.first().toList(), expectedPath);

    const auto exported = route.toGpx();
    QVERIFY(exported);
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto path = directory.filePath(QStringLiteral("reversed-measurement.gpx"));
    QVERIFY(exported->saveTo(path, QStringLiteral("OsmAndRouterV2")));
    const auto reloaded = OsmAnd::GpxDocument::loadFrom(path);
    QVERIFY(reloaded);
    QCOMPARE(reloaded->routes.size(), 1);
    const auto &controls = reloaded->routes.first()->points;
    QCOMPARE(controls.size(), 3);
    QCOMPARE(controls.at(0)->getValues().value(QStringLiteral("profile")).toString(), QStringLiteral("bicycle"));
    QCOMPARE(controls.at(1)->getValues().value(QStringLiteral("profile")).toString(), QStringLiteral("car"));
    MeasureRoute reopened;
    QVERIFY(reopened.load(*reloaded));
    const auto reopenedPaths = reopened.paths();
    QCOMPARE(reopenedPaths.size(), 1);
    const auto reopenedPath = reopenedPaths.first().toList();
    QCOMPARE(reopenedPath.size(), expectedPath.size());
    for (qsizetype i = 0; i < reopenedPath.size(); ++i)
        QVERIFY(QLineF(reopenedPath.at(i).toPointF(), expected.at(i)).length() < 1e-7);

    QVERIFY(route.undo());
    QTRY_VERIFY_WITH_TIMEOUT(!route.calculating(), 30000);
    QVERIFY2(route.routingError().isEmpty(), qPrintable(route.routingError()));
    QCOMPARE(route.paths(), forward);
    QVERIFY(route.redo());
    QTRY_VERIFY_WITH_TIMEOUT(!route.calculating(), 30000);
    QVERIFY2(route.routingError().isEmpty(), qPrintable(route.routingError()));
    QCOMPARE(route.paths(), reversed);
}
