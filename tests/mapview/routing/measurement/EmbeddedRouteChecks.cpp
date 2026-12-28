#include <OsmAndCore/QtExtensions.h>

#include "EmbeddedRouteChecks.h"
#include "routing/measurement/MeasureRoute.h"
#include "tracks/Tracks.h"

#include <QTemporaryDir>
#include <QtTest>
#include <OsmAndCore/GpxDocument.h>

namespace EmbeddedRouteChecks
{
void ignoresEmptySegmentWhenEditing(
    const std::shared_ptr<OsmAnd::GpxDocument> &relocated,
    const QUrl &fixture)
{
    const auto embedded = relocated->tracks.first()->segments.first();
    const auto embeddedControls = relocated->routes.first();
    // Empty GPX segments have no editable points and must not shift the
    // geometry and metadata belonging to the subsequent routed segment.
    relocated->tracks.first()->segments.prepend(std::make_shared<OsmAnd::GpxDocument::TrkSegment>());
    MeasureRoute withEmptySegment;
    withEmptySegment.setRoutingMaps({fixture});
    QVERIFY(withEmptySegment.load(*relocated));
    QCOMPARE(withEmptySegment.paths().size(), 2);
    QList<QVariant> expectedEmbedded;
    for (const auto &point : embedded->points)
        expectedEmbedded.append(QPointF(point->position.longitude, point->position.latitude));
    QCOMPARE(withEmptySegment.paths().first().toList(), expectedEmbedded);
    const auto emptyFirstExport = withEmptySegment.toGpx();
    QVERIFY(emptyFirstExport);
    QCOMPARE(emptyFirstExport->tracks.first()->segments.first()->routeSegments.size(), embedded->routeSegments.size());
    const QTemporaryDir emptyDirectory;
    QVERIFY(emptyDirectory.isValid());
    Tracks emptyTracks(emptyDirectory.path());
    QVERIFY2(emptyTracks.saveRoute(*emptyFirstExport, QStringLiteral("Empty segment"), true),
             qPrintable(emptyTracks.error()));
    const auto emptyReloaded = emptyTracks.document(0);
    QVERIFY(emptyReloaded);
    MeasureRoute emptyReopened;
    QVERIFY(emptyReopened.load(*emptyReloaded));
    QCOMPARE(emptyReopened.paths().first().toList(), expectedEmbedded);
    const int plainStart = embeddedControls->points.size();
    const auto originalPlain = withEmptySegment.points().at(plainStart).toPointF();
    QVERIFY(withEmptySegment.movePoint(plainStart, originalPlain + QPointF(0.00001, 0)));
    QCOMPARE(withEmptySegment.paths().first().toList(), expectedEmbedded);
    const auto editedEmptyExport = withEmptySegment.toGpx();
    QVERIFY(editedEmptyExport);
    QCOMPARE(editedEmptyExport->tracks.first()->segments.first()->routeSegments.size(), embedded->routeSegments.size());
    QVERIFY(withEmptySegment.undo());
    QCOMPARE(withEmptySegment.paths().first().toList(), expectedEmbedded);
    QVERIFY(withEmptySegment.redo());
    QCOMPARE(withEmptySegment.paths().first().toList(), expectedEmbedded);
    relocated->tracks.first()->segments.removeFirst();
}

void rejectsUncoveredSegment(
    const std::shared_ptr<const OsmAnd::GpxDocument> &recorded, const QVariantList &originalMixedPaths, const QUrl &fixture)
{
    MeasureRoute whollyUncovered;
    whollyUncovered.setRoutingMaps({fixture});
    QVERIFY(whollyUncovered.load(*recorded, 0));
    QVERIFY(whollyUncovered.previewApproximation(QStringLiteral("car"), 100));
    QTRY_VERIFY_WITH_TIMEOUT(!whollyUncovered.approximating(), 30000);
    QVERIFY(!whollyUncovered.approximationError().isEmpty());
    QVERIFY(!whollyUncovered.approximationPreview());
    QVERIFY(!whollyUncovered.applyApproximation());
    QCOMPARE(whollyUncovered.paths().first(), originalMixedPaths.first());
}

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

void alignsControlsAfterPlainSegment(
    const std::shared_ptr<const OsmAnd::GpxDocument> &savedApproximation,
    const QVariantList &reopenedPaths)
{
    // A plain segment before an embedded route must not shift its controls.
    // GPX files in the wild may omit the empty route for the plain segment.
    auto mixedDocument = std::const_pointer_cast<OsmAnd::GpxDocument>(savedApproximation);
    auto plain = std::make_shared<OsmAnd::GpxDocument::TrkSegment>();
    auto plainPoint = std::make_shared<OsmAnd::GpxDocument::WptPt>();
    plainPoint->position = {56.9, 24.1};
    plain->points.append(plainPoint);
    mixedDocument->tracks.first()->segments.prepend(plain);
    MeasureRoute compactMixed;
    QVERIFY(compactMixed.load(*mixedDocument));
    QCOMPARE(compactMixed.points().size(), 4);
    QCOMPARE(compactMixed.paths().at(1), reopenedPaths.first());
    MeasureRoute selectedMixed;
    QVERIFY(selectedMixed.load(*mixedDocument, 1));
    QCOMPARE(selectedMixed.paths().first(), reopenedPaths.first());
    mixedDocument->routes.prepend(std::make_shared<OsmAnd::GpxDocument::Route>());
    MeasureRoute alignedMixed;
    QVERIFY(alignedMixed.load(*mixedDocument));
    QCOMPARE(alignedMixed.points().size(), 4);
    QCOMPARE(alignedMixed.paths().at(1), reopenedPaths.first());
    mixedDocument->routes.removeFirst();
    mixedDocument->tracks.first()->segments.removeFirst();
}

void retainsRouteWhenEditingAnotherSegment(
    const std::shared_ptr<const OsmAnd::GpxDocument> &savedApproximation)
{
    // Editing another segment must not discard this segment's embedded route.
    auto multi = std::const_pointer_cast<OsmAnd::GpxDocument>(savedApproximation);
    auto extra = std::make_shared<OsmAnd::GpxDocument::TrkSegment>();
    auto extraPoint = std::make_shared<OsmAnd::GpxDocument::WptPt>();
    extraPoint->position = {56.9, 24.1};
    extra->points.append(extraPoint);
    multi->tracks.first()->segments.append(extra);
    MeasureRoute mixedSegments;
    QVERIFY(mixedSegments.load(*multi));
    const auto routedPath = mixedSegments.paths().first();
    QVERIFY(mixedSegments.movePoint(3, {24.11, 56.9}));
    QVERIFY(mixedSegments.routingError().isEmpty());
    QCOMPARE(mixedSegments.paths().first(), routedPath);
    QVERIFY(mixedSegments.toGpx());
    QVERIFY(mixedSegments.undo());
    QVERIFY(mixedSegments.redo());
    QCOMPARE(mixedSegments.paths().first(), routedPath);
    multi->tracks.first()->segments.removeLast();
}

static void compareSavedGeometry(const QVariantList &reopenedPaths, const QVariantList &approximatedPaths)
{
    QCOMPARE(reopenedPaths.size(), approximatedPaths.size());
    // The native GPX writer serializes coordinates to seven decimal places.
    constexpr double coordinateTolerance = 5.00001e-8;
    for (qsizetype pathIndex = 0; pathIndex < approximatedPaths.size(); ++pathIndex) {
        const auto reopenedPath = reopenedPaths.at(pathIndex).toList();
        const auto originalPath = approximatedPaths.at(pathIndex).toList();
        QCOMPARE(reopenedPath.size(), originalPath.size());
        for (qsizetype pointIndex = 0; pointIndex < originalPath.size(); ++pointIndex) {
            const auto reopenedPoint = reopenedPath.at(pointIndex).toPointF();
            const auto originalPoint = originalPath.at(pointIndex).toPointF();
            QVERIFY(qAbs(reopenedPoint.x() - originalPoint.x()) <= coordinateTolerance);
            QVERIFY(qAbs(reopenedPoint.y() - originalPoint.y()) <= coordinateTolerance);
        }
    }
}

void roundTripsMatchedGeometry(
    const std::shared_ptr<const OsmAnd::GpxDocument> &savedApproximation,
    const std::shared_ptr<const OsmAnd::GpxDocument> &approximated,
    MeasureRoute *measurement,
    const QUrl &fixture)
{
    MeasureRoute reopenedApproximation;
    QVERIFY(reopenedApproximation.load(*savedApproximation));
    QCOMPARE(reopenedApproximation.points().size(), 3);
    QVERIFY(!reopenedApproximation.calculating());
    QVERIFY2(reopenedApproximation.routingError().isEmpty(), qPrintable(reopenedApproximation.routingError()));
    const auto reopenedPaths = reopenedApproximation.paths();
    const auto approximatedPaths = measurement->paths();
    compareSavedGeometry(reopenedPaths, approximatedPaths);
    if (QTest::currentTestFailed())
        return;
    const auto roundTrip = reopenedApproximation.toGpx();
    QVERIFY(roundTrip);
    QVERIFY(!roundTrip->tracks.first()->segments.first()->routeSegments.isEmpty());
    QCOMPARE(roundTrip->routes.first()->points.size(), 3);
    EmbeddedRouteChecks::alignsControlsAfterPlainSegment(savedApproximation, reopenedPaths);
    if (QTest::currentTestFailed())
        return;
    const QTemporaryDir secondDirectory;
    QVERIFY(secondDirectory.isValid());
    Tracks secondTracks(secondDirectory.path());
    QVERIFY(secondTracks.saveRoute(*roundTrip, QStringLiteral("Second copy"), true));
    const auto secondDocument = secondTracks.document(0);
    QVERIFY(secondDocument);
    MeasureRoute twiceReopened;
    QVERIFY(twiceReopened.load(*secondDocument));
    QVERIFY(twiceReopened.routingError().isEmpty());
    QCOMPARE(twiceReopened.paths(), reopenedApproximation.paths());
    const auto secondSegment = secondDocument->tracks.first()->segments.first();
    QCOMPARE(secondSegment->routeSegments.size(), savedApproximation->tracks.first()->segments.first()->routeSegments.size());
    QCOMPARE(secondSegment->routeTypes.size(), savedApproximation->tracks.first()->segments.first()->routeTypes.size());
    EmbeddedRouteChecks::retainsRouteWhenEditingAnotherSegment(savedApproximation);
    if (QTest::currentTestFailed())
        return;
    for (qsizetype i = 0; i < secondSegment->routeSegments.size(); ++i) {
        const auto a = savedApproximation->tracks.first()->segments.first()->routeSegments.at(i);
        const auto b = secondSegment->routeSegments.at(i);
        QCOMPARE(b->startTrackPointIndex, a->startTrackPointIndex);
        QCOMPARE(b->length, a->length);
        QCOMPARE(b->turnType, a->turnType);
        QCOMPARE(b->types, a->types);
    }
    reopenedApproximation.setRoutingMaps({fixture});
    QVERIFY(reopenedApproximation.movePoint(1, {24.1641, 56.9251}));
    QTRY_VERIFY_WITH_TIMEOUT(!reopenedApproximation.calculating(), 30000);
    QVERIFY2(reopenedApproximation.routingError().isEmpty(), qPrintable(reopenedApproximation.routingError()));
    QVERIFY(reopenedApproximation.paths() != reopenedPaths);
    QVERIFY(reopenedApproximation.undo());
    QVERIFY(reopenedApproximation.routingError().isEmpty());
    QCOMPARE(reopenedApproximation.paths(), reopenedPaths);
    EmbeddedRouteChecks::preservesRouteOnInterruptedRecalculation(savedApproximation, fixture);
    if (QTest::currentTestFailed())
        return;
    EmbeddedRouteChecks::rejectsPartialLoopRecalculation(approximated, fixture);
    if (QTest::currentTestFailed())
        return;
    EmbeddedRouteChecks::recoversDamagedMetadata(secondDocument, fixture);
    if (QTest::currentTestFailed())
        return;
}

void invalidatesReorderedGeometryWithoutMaps(
    const std::shared_ptr<const OsmAnd::GpxDocument> &mixedReloaded,
    const QVariant &embeddedPath,
    qsizetype boundary,
    qsizetype embeddedParts,
    qsizetype embeddedTypes)
{
    MeasureRoute reopenedMixed;
    QVERIFY(reopenedMixed.load(*mixedReloaded));
    QVERIFY2(reopenedMixed.routingError().isEmpty(), qPrintable(reopenedMixed.routingError()));
    QCOMPARE(reopenedMixed.paths().first(), embeddedPath);
    // Reordering an embedded segment must not keep geometry for the old
    // control-point order. Undo restores that exact embedded route without maps.
    const auto embeddedControlsBefore = reopenedMixed.points();
    QVERIFY(embeddedControlsBefore.size() >= 3);
    QVERIFY(reopenedMixed.reorderPoint(0, 1));
    QCOMPARE(reopenedMixed.points().at(0), embeddedControlsBefore.at(1));
    QCOMPARE(reopenedMixed.points().at(1), embeddedControlsBefore.at(0));
    QVERIFY(reopenedMixed.paths().first() != embeddedPath);
    QVERIFY(reopenedMixed.undo());
    QCOMPARE(reopenedMixed.points(), embeddedControlsBefore);
    QCOMPARE(reopenedMixed.paths().first(), embeddedPath);
    const auto mixedRoundTrip = reopenedMixed.toGpx();
    QVERIFY(mixedRoundTrip);
    QCOMPARE(mixedRoundTrip->tracks.first()->segments.first()->routeSegments.size(), embeddedParts);
    QCOMPARE(mixedRoundTrip->tracks.first()->segments.first()->routeTypes.size(), embeddedTypes);
    QCOMPARE(mixedRoundTrip->routes.first()->points.first()->getValues().value(QStringLiteral("profile")).toString(),
             QStringLiteral("bicycle"));
    // Inserting just before the gap invalidates the first embedded route.
    // Without maps we must not export its old geometry, even after redo.
    const auto tailBeforeInsert = reopenedMixed.paths().last();
    const auto insertPoint = embeddedControlsBefore.at(boundary).toPointF() + QPointF(.00001, 0);
    QVERIFY(reopenedMixed.addAfter(boundary, insertPoint));
    QCOMPARE(reopenedMixed.points().at(boundary + 1).toPointF(), insertPoint);
    QCOMPARE(reopenedMixed.paths().last(), tailBeforeInsert);
    QVERIFY(!reopenedMixed.routingError().isEmpty());
    QVERIFY(!reopenedMixed.toGpx());
    QVERIFY(reopenedMixed.undo());
    QCOMPARE(reopenedMixed.points(), embeddedControlsBefore);
    QCOMPARE(reopenedMixed.paths().first(), embeddedPath);
    QVERIFY(reopenedMixed.routingError().isEmpty());
    QVERIFY(reopenedMixed.toGpx());
    QVERIFY(reopenedMixed.redo());
    QVERIFY(!reopenedMixed.routingError().isEmpty());
    QVERIFY(!reopenedMixed.toGpx());
}

void comparesLiveAndSavedTurns(Tracks &tracks, MeasureRoute *measurement, const QUrl &fixture)
{
    const auto document = tracks.document(0);
    QVERIFY(document);
    QCOMPARE(document->creator, QStringLiteral("OsmAndRouterV2"));
    QCOMPARE(document->tracks.size(), 1);
    const auto track = document->tracks.constFirst();
    QVERIFY(track);
    QCOMPARE(track->segments.size(), 1);
    const auto segment = track->segments.constFirst();
    QVERIFY(segment);
    QVERIFY(segment->points.size() > 5 && !segment->routeTypes.isEmpty());
    QCOMPARE(document->routes.size(), 1);
    const auto route = document->routes.constFirst();
    QVERIFY(route);
    const auto controls = route->points;
    QCOMPARE(controls.size(), 3);
    for (const auto &control : controls)
        QVERIFY(control);
    QCOMPARE(controls.at(0)->getValues().value(QStringLiteral("profile")).toString(), QStringLiteral("car"));
    QVERIFY(!controls.at(1)->getValues().contains(QStringLiteral("profile")));
    QCOMPARE(controls.at(2)->getValues().value(QStringLiteral("trkpt_idx")).toInt(), segment->points.size() - 1);
    for (const auto &part : segment->routeSegments) {
        QVERIFY(part);
        QVERIFY(part->startTrackPointIndex.toInt() >= 0);
        QVERIFY(part->startTrackPointIndex.toInt() + part->length.toInt() <= segment->points.size());
    }
    const auto liveDocument = measurement->toGpx();
    QVERIFY(liveDocument);
    const auto live = RouteProvider::followTrack({liveDocument}, {fixture}, QStringLiteral("car"), {});
    const auto reopened = RouteProvider::followTrack({document}, {fixture}, QStringLiteral("car"), {});
    QVERIFY(live.error.isEmpty() && reopened.error.isEmpty());
    QVERIFY(!reopened.steps.isEmpty());
    QCOMPARE(live.steps.size(), reopened.steps.size());
    for (qsizetype i = 0; i < live.steps.size(); ++i) {
        QCOMPARE(live.steps.at(i).turn, reopened.steps.at(i).turn);
        QCOMPARE(live.steps.at(i).pointIndex, reopened.steps.at(i).pointIndex);
    }
}
}
