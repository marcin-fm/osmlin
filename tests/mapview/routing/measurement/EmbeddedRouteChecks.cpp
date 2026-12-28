#include <OsmAndCore/QtExtensions.h>

#include "EmbeddedRouteChecks.h"
#include "routing/measurement/MeasureRoute.h"
#include "tracks/Tracks.h"

#include <QTemporaryDir>
#include <QtTest>
#include <OsmAndCore/GpxDocument.h>

namespace EmbeddedRouteChecks
{
void preservesRouteOnInterruptedRecalculation(
    const std::shared_ptr<const OsmAnd::GpxDocument> &savedApproximation, const QUrl &fixture)
{
    // Recalculation with no maps must not replace the usable embedded route.
    MeasureRoute noMaps;
    QVERIFY(noMaps.load(*savedApproximation));
    const auto savedPaths = noMaps.paths();
    const auto savedPoints = noMaps.points();
    QVERIFY(!noMaps.recalculateAll());
    QVERIFY(!noMaps.recalculationError().isEmpty());
    QVERIFY(noMaps.routingError().isEmpty());
    QVERIFY(noMaps.toGpx());
    QCOMPARE(noMaps.paths(), savedPaths);
    QCOMPARE(noMaps.points(), savedPoints);
    // Cancellation must also leave the embedded route visible.
    noMaps.setRoutingMaps({fixture});
    QVERIFY(noMaps.recalculateAll());
    noMaps.cancelRouting();
    QTRY_VERIFY_WITH_TIMEOUT(!noMaps.calculating(), 30000);
    QVERIFY(!noMaps.recalculationError().isEmpty());
    QVERIFY(noMaps.toGpx());
    QCOMPARE(noMaps.paths(), savedPaths);
    QCOMPARE(noMaps.points(), savedPoints);
    QVERIFY(noMaps.recalculateAll());
    QVERIFY(noMaps.recalculationError().isEmpty());
    QTRY_VERIFY_WITH_TIMEOUT(!noMaps.calculating(), 30000);
    QVERIFY2(noMaps.routingError().isEmpty(), qPrintable(noMaps.routingError()));
    QVERIFY2(noMaps.recalculationError().isEmpty(), qPrintable(noMaps.recalculationError()));
    QCOMPARE(noMaps.points(), savedPoints);
    QVERIFY(noMaps.toGpx());
    QVERIFY(noMaps.undo());
    QCOMPARE(noMaps.paths(), savedPaths);
    QCOMPARE(noMaps.points(), savedPoints);
    MeasureRoute invalidated;
    QVERIFY(invalidated.load(*savedApproximation));
    invalidated.setRoutingMaps({fixture});
    const auto beforeMapChange = invalidated.paths();
    QVERIFY(invalidated.recalculateAll());
    invalidated.setRoutingMaps({});
    QTRY_VERIFY_WITH_TIMEOUT(!invalidated.calculating(), 30000);
    QCOMPARE(invalidated.paths(), beforeMapChange);
    QVERIFY(invalidated.recalculationError().isEmpty());
    QVERIFY(invalidated.toGpx());
    invalidated.setRoutingMaps({fixture});
    QVERIFY(invalidated.recalculateAll());
    QVERIFY(invalidated.movePoint(1, {24.1641, 56.9251}));
    const auto afterEdit = invalidated.points();
    QTRY_VERIFY_WITH_TIMEOUT(!invalidated.calculating(), 30000);
    QCOMPARE(invalidated.points(), afterEdit);
    QVERIFY(invalidated.recalculationError().isEmpty());
}

void rejectsPartialLoopRecalculation(
    const std::shared_ptr<const OsmAnd::GpxDocument> &approximated, const QUrl &fixture)
{
    // A saved loop with coincident controls must not be discarded when another
    // segment has routable legs. Reject the operation before changing either.
    const QTemporaryDir loopDirectory;
    QVERIFY(loopDirectory.isValid());
    Tracks loopTracks(loopDirectory.path());
    QVERIFY(loopTracks.saveRoute(*approximated, QStringLiteral("Loop"), true));
    const auto loopDocument = std::const_pointer_cast<OsmAnd::GpxDocument>(loopTracks.document(0));
    QVERIFY(loopDocument);
    auto loopControls = loopDocument->routes.first();
    loopControls->points[1]->position = loopControls->points.first()->position;
    QVERIFY(loopDocument->tracks.first()->segments.first()->points.size() > 2);
    QVERIFY(loopDocument->tracks.first()->segments.first()->points[1]->position
            != loopDocument->tracks.first()->segments.first()->points.first()->position);
    loopDocument->tracks.first()->segments.append(approximated->tracks.first()->segments.first());
    loopDocument->routes.append(approximated->routes.first());
    MeasureRoute loop;
    loop.setRoutingMaps({fixture});
    QVERIFY(loop.load(*loopDocument));
    QTRY_VERIFY_WITH_TIMEOUT(!loop.calculating(), 30000);
    QVERIFY2(loop.routingError().isEmpty(), qPrintable(loop.routingError()));
    const auto loopPaths = loop.paths();
    const auto loopPoints = loop.points();
    QCOMPARE(loopPaths.size(), 2);
    QVERIFY(loopPaths.first().toList().size() > 2);
    const auto loopExport = loop.toGpx();
    QVERIFY(loopExport);
    QCOMPARE(loopExport->tracks.first()->segments.first()->points.size(),
             loopDocument->tracks.first()->segments.first()->points.size());
    QCOMPARE(loopExport->tracks.first()->segments.first()->routeSegments.size(),
             loopDocument->tracks.first()->segments.first()->routeSegments.size());
    QVERIFY(!loopExport->tracks.first()->segments.first()->routeSegments.isEmpty());
    QVERIFY(!loop.recalculateAll());
    QVERIFY(!loop.recalculationError().isEmpty());
    QCOMPARE(loop.paths(), loopPaths);
    QCOMPARE(loop.points(), loopPoints);
    const auto loopAfter = loop.toGpx();
    QVERIFY(loopAfter);
    QCOMPARE(loopAfter->tracks.first()->segments.first()->routeSegments.size(),
             loopExport->tracks.first()->segments.first()->routeSegments.size());
}

void recoversDamagedMetadata(
    const std::shared_ptr<const OsmAnd::GpxDocument> &secondDocument, const QUrl &fixture)
{
    // Broken segment lengths must not be trusted as an embedded route either.
    auto mutableDocument = std::const_pointer_cast<OsmAnd::GpxDocument>(secondDocument);
    auto damagedSegment = mutableDocument->tracks.first()->segments.first().shared_ptr();
    const auto originalLength = damagedSegment->routeSegments.first()->length;
    damagedSegment->routeSegments.first()->length = QStringLiteral("999999");
    MeasureRoute damagedBundle;
    QVERIFY(damagedBundle.load(*mutableDocument));
    QVERIFY(!damagedBundle.routingError().isEmpty());
    QVERIFY(!damagedBundle.toGpx());
    QVERIFY(!damagedBundle.recalculateAll());
    QVERIFY(!damagedBundle.routingError().isEmpty());
    QVERIFY(!damagedBundle.toGpx());
    damagedBundle.setRoutingMaps({fixture});
    QTRY_VERIFY_WITH_TIMEOUT(!damagedBundle.calculating(), 30000);
    QVERIFY2(damagedBundle.routingError().isEmpty(), qPrintable(damagedBundle.routingError()));
    QVERIFY(damagedBundle.toGpx());
    damagedSegment->routeSegments.first()->length = originalLength;

    // Broken control indices fall back to routing the control points.
    auto damagedControl = mutableDocument->routes.first()->points[1].shared_ptr();
    auto badIndex = std::make_shared<OsmAnd::GpxExtensions::GpxExtension>();
    badIndex->name = QStringLiteral("trkpt_idx");
    badIndex->value = QStringLiteral("999999");
    damagedControl->removeExtension(QStringLiteral("trkpt_idx"));
    damagedControl->addExtension(badIndex);
    MeasureRoute damaged;
    QVERIFY(damaged.load(*mutableDocument));
    QVERIFY(!damaged.routingError().isEmpty()); // Falls back to routing without a map.
    damaged.setRoutingMaps({fixture});
    QTRY_VERIFY_WITH_TIMEOUT(!damaged.calculating(), 30000);
    QVERIFY2(damaged.routingError().isEmpty(), qPrintable(damaged.routingError()));
    QVERIFY(damaged.toGpx());

    damagedSegment->routeSegments.clear();
    MeasureRoute missingMetadata;
    QVERIFY(missingMetadata.load(*mutableDocument));
    QVERIFY(missingMetadata.routingError().isEmpty());
    QCOMPARE(missingMetadata.points().size(), damagedSegment->points.size());
}
}
