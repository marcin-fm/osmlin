#include <OsmAndCore/QtExtensions.h>

#include "MapViewTest.h"
#include "MeasurementSegmentTest.h"
#include "routing/measurement/MeasureRoute.h"
#include "tracks/Tracks.h"

#include <OsmAndCore/GpxDocument.h>
#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QtTest>

static bool appendEquallySpacedPoints(MeasureRoute &route, int count)
{
    for (int i = 0; i < count; ++i) {
        if (!route.append({24 + i * .01, 57}))
            return false;
    }
    return true;
}

void MapViewTest::editsMeasurementSegments()
{
    MeasureRoute route;
    QVERIFY(appendEquallySpacedPoints(route, 6));
    const auto original = route.points();
    const auto fullDistance = route.distanceMeters();
    QVERIFY(!route.reorderPoint(-1, 0));
    QVERIFY(!route.reorderPoint(0, 0));
    QVERIFY(!route.reorderPoint(0, original.size()));
    QCOMPARE(route.points(), original);
    QVERIFY(route.reorderPoint(1, 2));
    QCOMPARE(route.points().at(1), original.at(2));
    QCOMPARE(route.points().at(2), original.at(1));
    QCOMPARE(route.selectedIndex(), 2);
    auto reordered = route.toGpx();
    QVERIFY(reordered);
    QCOMPARE(reordered->tracks.size(), 1);
    QVERIFY(reordered->tracks.first());
    MeasureRoute reopened;
    QVERIFY(reopened.load(*reordered));
    QCOMPARE(reopened.points(), route.points());
    QVERIFY(route.undo());
    QCOMPARE(route.points(), original);
    QVERIFY(route.redo());
    QVERIFY(route.undo());
    QVERIFY(!route.editPoint(-1, MeasureRoute::TrimBefore));
    QVERIFY(!route.editPoint(0, MeasureRoute::SplitAfter));
    QVERIFY(!route.editPoint(1, MeasureRoute::SplitBefore));
    QVERIFY(!route.editPoint(4, MeasureRoute::SplitAfter));
    QVERIFY(!route.editPoint(5, MeasureRoute::TrimAfter));
    QVERIFY(route.editPoint(2, MeasureRoute::SplitAfter));
    QCOMPARE(route.paths().size(), 2);
    QCOMPARE(route.paths().first().toList(), original.sliced(0, 3));
    QCOMPARE(route.paths().last().toList(), original.sliced(3));
    const QPointF insertedBoundary(24.025, 57);
    QVERIFY(route.addAfter(2, insertedBoundary));
    QCOMPARE(route.paths().first().toList(),
             (QVariantList{original.at(0), original.at(1), original.at(2), QVariant::fromValue(insertedBoundary)}));
    QCOMPARE(route.paths().last().toList(), original.sliced(3));
    const QPointF movedBoundaryPoint(24.026, 57);
    QVERIFY(route.movePoint(3, movedBoundaryPoint));
    QCOMPARE(route.paths().first().toList(),
             (QVariantList{original.at(0), original.at(1), original.at(2), QVariant::fromValue(movedBoundaryPoint)}));
    QCOMPARE(route.paths().last().toList(), original.sliced(3));
    QVERIFY(route.undo());
    QCOMPARE(route.paths().first().toList(),
             (QVariantList{original.at(0), original.at(1), original.at(2), QVariant::fromValue(insertedBoundary)}));
    QCOMPARE(route.paths().last().toList(), original.sliced(3));
    QVERIFY(route.undo());
    QCOMPARE(route.paths().first().toList(), original.sliced(0, 3));
    QVERIFY(route.redo());
    QCOMPARE(route.paths().first().toList(),
             (QVariantList{original.at(0), original.at(1), original.at(2), QVariant::fromValue(insertedBoundary)}));
    auto insertedSaved = route.toGpx();
    QVERIFY(insertedSaved);
    MeasureRoute insertedReloaded;
    QVERIFY(insertedReloaded.load(*insertedSaved));
    QCOMPARE(insertedReloaded.paths(), route.paths());
    QVERIFY(route.undo());
    QVERIFY(route.reorderPoint(2, 3));
    QCOMPARE(route.paths().first().toList(), (QVariantList{original.at(0), original.at(1), original.at(3), original.at(2)}));
    QCOMPARE(route.paths().last().toList(), original.sliced(4));
    auto movedBoundary = route.toGpx();
    QVERIFY(movedBoundary);
    QCOMPARE(movedBoundary->tracks.size(), 1);
    QVERIFY(movedBoundary->tracks.first());
    MeasureRoute boundaryReload;
    QVERIFY(boundaryReload.load(*movedBoundary));
    QCOMPARE(boundaryReload.paths(), route.paths());
    QVERIFY(route.undo());
    QCOMPARE(route.paths().first().toList(), original.sliced(0, 3));
    QVERIFY(route.reorderPoint(3, 2));
    QCOMPARE(route.paths().first().toList(), (QVariantList{original.at(0), original.at(1), original.at(3), original.at(2)}));
    QVERIFY(route.undo());
    QVERIFY(route.redo());
    QCOMPARE(route.paths(), boundaryReload.paths());
    QVERIFY(route.undo());
    QVERIFY(route.reorderPoint(4, 5));
    QVERIFY(route.undo());
    QVERIFY(route.distanceMeters() < fullDistance);
    const auto splitDocument = route.toGpx();
    QVERIFY(splitDocument);
    QCOMPARE(splitDocument->tracks.size(), 1);
    QVERIFY(splitDocument->tracks.first());
    QCOMPARE(splitDocument->tracks.first()->segments.size(), 2);
    const auto splitPaths = route.paths();
    route.setSelectedIndex(2);
    QVERIFY(!route.setRoutingProfile("car", MeasureRoute::AfterPoint));
    route.setSelectedIndex(3);
    QVERIFY(!route.setRoutingProfile("car", MeasureRoute::BeforePoint));
    QCOMPARE(route.paths(), splitPaths);
    QCOMPARE(route.routingProfile(), QString());
    QVERIFY(!route.setRoutingProfile("car", MeasureRoute::IncomingLeg));
    QVERIFY(route.setRoutingProfile("car", MeasureRoute::OutgoingLeg));
    QVERIFY(route.hasRoutedLegs());
    QCOMPARE(route.routingProfile(), QString());
    QVERIFY(route.undo());
    QVERIFY(!route.hasRoutedLegs());
    QVERIFY(!route.editPoint(3, MeasureRoute::TrimBefore));
    QVERIFY(!route.editPoint(2, MeasureRoute::TrimAfter));
    QVERIFY(route.editPoint(3, MeasureRoute::JoinSegments));
    QCOMPARE(route.paths().size(), 1);
    QCOMPARE(route.distanceMeters(), fullDistance);
    QVERIFY(route.undo());
    QCOMPARE(route.paths().size(), 2);
    QVERIFY(route.redo());
    QCOMPARE(route.paths().size(), 1);
    MeasureRoute joinedReload;
    const auto joinedDocument = route.toGpx();
    QVERIFY(joinedDocument);
    QCOMPARE(joinedDocument->tracks.size(), 1);
    QVERIFY(joinedDocument->tracks.first());
    QVERIFY(joinedReload.load(*joinedDocument));
    QCOMPARE(joinedReload.paths(), route.paths());
    QVERIFY(route.undo());
    QVERIFY(route.editPoint(1, MeasureRoute::TrimBefore));
    QCOMPARE(route.points(), original.sliced(1));
    QCOMPARE(route.paths().size(), 2);
    QVERIFY(route.undo());
    QVERIFY(route.editPoint(4, MeasureRoute::TrimAfter));
    QCOMPARE(route.points(), original.first(5));
    QCOMPARE(route.paths().size(), 2);
    QVERIFY(route.undo());
}

void MeasurementSegmentTest::removesEitherSideOfGap()
{
    MeasureRoute route;
    QVERIFY(appendEquallySpacedPoints(route, 6));
    const auto original = route.points();
    QVERIFY(route.editPoint(2, MeasureRoute::SplitAfter));
    QVERIFY(route.removePoint(2));
    QCOMPARE(route.paths().first().toList(), original.sliced(0, 2));
    QCOMPARE(route.paths().last().toList(), original.sliced(3));
    QVERIFY(route.undo());
    QCOMPARE(route.paths().first().toList(), original.sliced(0, 3));
    QVERIFY(route.redo());
    QCOMPARE(route.paths().first().toList(), original.sliced(0, 2));
    const auto removedGapSaved = route.toGpx();
    MeasureRoute removedGapReloaded;
    QVERIFY(removedGapSaved && removedGapReloaded.load(*removedGapSaved));
    QCOMPARE(removedGapReloaded.paths(), route.paths());
    QVERIFY(route.undo());

    // Removing the first point after a split moves the split to the next point.
    QVERIFY(route.removePoint(3));
    QCOMPARE(route.paths().size(), 2);
    QCOMPARE(route.paths().first().toList(), original.sliced(0, 3));
    QCOMPARE(route.paths().last().toList(), original.sliced(4));
    QVERIFY(route.undo());
    QCOMPARE(route.paths().last().toList(), original.sliced(3));
    QVERIFY(route.redo());
    const auto removedStartSaved = route.toGpx();
    MeasureRoute removedStartReloaded;
    QVERIFY(removedStartSaved && removedStartReloaded.load(*removedStartSaved));
    QCOMPARE(removedStartReloaded.paths(), route.paths());

    QVERIFY(route.undo());
}

void MeasurementSegmentTest::movesGapOwnerToEnd()
{
    MeasureRoute route;
    QVERIFY(appendEquallySpacedPoints(route, 6));
    const auto original = route.points();
    QVERIFY(route.editPoint(2, MeasureRoute::SplitAfter));
    QVERIFY(route.reorderPoint(2, 5));
    QCOMPARE(route.points().last(), original.at(2));
    auto distantSaved = route.toGpx();
    QVERIFY(distantSaved);
    MeasureRoute distantReloaded;
    QVERIFY(distantReloaded.load(*distantSaved));
    QCOMPARE(distantReloaded.paths(), route.paths());
    QVERIFY(route.undo());
    QVERIFY(route.redo());
    QCOMPARE(route.paths(), distantReloaded.paths());
    QVERIFY(route.undo());
}

void MeasurementSegmentTest::movesLastPointBeforeGap()
{
    MeasureRoute route;
    QVERIFY(appendEquallySpacedPoints(route, 6));
    const auto original = route.points();
    QVERIFY(route.editPoint(2, MeasureRoute::SplitAfter));
    QVERIFY(route.reorderPoint(5, 1));
    QCOMPARE(route.points().at(1), original.at(5));
    QCOMPARE(route.paths().first().toList(),
             (QVariantList{original.at(0), original.at(5), original.at(1), original.at(2)}));
    auto distantBackwardSaved = route.toGpx();
    QVERIFY(distantBackwardSaved);
    MeasureRoute distantBackwardReloaded;
    QVERIFY(distantBackwardReloaded.load(*distantBackwardSaved));
    QCOMPARE(distantBackwardReloaded.paths(), route.paths());
    QVERIFY(route.undo());
    QVERIFY(route.redo());
    QCOMPARE(route.paths(), distantBackwardReloaded.paths());
    QVERIFY(route.undo());
}

void MeasurementSegmentTest::reversesTrailingSingletonAcrossTwoGaps()
{
    MeasureRoute route;
    QVERIFY(appendEquallySpacedPoints(route, 6));
    const auto original = route.points();
    QVERIFY(route.editPoint(2, MeasureRoute::SplitAfter));
    QVERIFY(route.editPoint(5, MeasureRoute::NewSegment));
    QVERIFY(route.startingSegment());
    QVERIFY(route.append({24.1, 57}));
    QVERIFY(!route.startingSegment());
    QCOMPARE(route.paths().size(), 3);
    QCOMPARE(route.paths().last().toList().size(), 1);
    QVERIFY(route.undo());
    QVERIFY(route.startingSegment());
    QVERIFY(route.redo());
    const auto threeSegmentDocument = route.toGpx();
    QVERIFY(threeSegmentDocument);
    QCOMPARE(threeSegmentDocument->tracks.size(), 1);
    QVERIFY(threeSegmentDocument->tracks.first());
    QCOMPARE(threeSegmentDocument->tracks.first()->segments.size(), 3);

    // Reversing two gaps must move the trailing one-point segment to the front.
    const auto threePaths = route.paths();
    route.setSelectedIndex(2);
    QVERIFY(route.reverse());
    const QVariantList reversedPaths{QVariantList{QPointF(24.1, 57)},
                                     QVariantList{original.at(5), original.at(4), original.at(3)},
                                     QVariantList{original.at(2), original.at(1), original.at(0)}};
    QCOMPARE(route.paths(), reversedPaths);
    QCOMPARE(route.selectedIndex(), 4);
    QVERIFY(route.undo());
    QCOMPARE(route.paths(), threePaths);
    QCOMPARE(route.selectedIndex(), 2);
    QVERIFY(route.redo());
    QCOMPARE(route.paths(), reversedPaths);
    QCOMPARE(route.selectedIndex(), 4);
}

void MapViewTest::editsTerminalAndPendingMeasurementProfileModes()
{
    // A pending new segment is a terminal gap even before its first point.
    MeasureRoute pendingMode;
    QVERIFY(appendEquallySpacedPoints(pendingMode, 4));
    QVERIFY(pendingMode.setRoutingProfile(QStringLiteral("car"), MeasureRoute::EntireRoute));
    QVERIFY(pendingMode.editPoint(3, MeasureRoute::NewSegment));
    const auto pendingPoints = pendingMode.points();
    QVERIFY(pendingMode.removePoint(3));
    QVERIFY(pendingMode.startingSegment());
    QCOMPARE(pendingMode.points(), pendingPoints.first(3));
    QVERIFY(pendingMode.undo());
    QVERIFY(pendingMode.startingSegment());
    QCOMPARE(pendingMode.points(), pendingPoints);
    pendingMode.setSelectedIndex(1);
    QVERIFY(pendingMode.setRoutingProfile(QStringLiteral("bicycle"), MeasureRoute::BeforePoint));
    QCOMPARE(pendingMode.routingProfile(), QStringLiteral("bicycle"));
    QVERIFY(pendingMode.undo());
    QCOMPARE(pendingMode.routingProfile(), QStringLiteral("car"));
    QVERIFY(pendingMode.redo());
    QCOMPARE(pendingMode.routingProfile(), QStringLiteral("bicycle"));
    QVERIFY(pendingMode.setRoutingProfile(QStringLiteral("pedestrian"), MeasureRoute::EntireRoute));
    QCOMPARE(pendingMode.routingProfile(), QStringLiteral("pedestrian"));
    QVERIFY(pendingMode.undo());
    QCOMPARE(pendingMode.routingProfile(), QStringLiteral("bicycle"));
    QVERIFY(pendingMode.append({24.05, 57}));
    QVERIFY(pendingMode.append({24.06, 57}));
    QCOMPARE(pendingMode.paths().size(), 2);
    QCOMPARE(pendingMode.routingProfile(), QStringLiteral("bicycle"));

    MeasureRoute terminalMode;
    QVERIFY(appendEquallySpacedPoints(terminalMode, 4));
    QVERIFY(terminalMode.editPoint(3, MeasureRoute::NewSegment));
    QVERIFY(terminalMode.append({24.05, 57}));
    QVERIFY(terminalMode.removePoint(4));
    terminalMode.setSelectedIndex(1);
    QVERIFY(terminalMode.setRoutingProfile(QStringLiteral("car"), MeasureRoute::BeforePoint));
    QCOMPARE(terminalMode.routingProfile(), QStringLiteral("car"));
    QVERIFY(terminalMode.undo());
    QVERIFY(terminalMode.routingProfile().isEmpty());
    QVERIFY(terminalMode.redo());
    QVERIFY(terminalMode.append({24.08, 57}));
    QCOMPARE(terminalMode.paths().size(), 2);
    QCOMPARE(terminalMode.routingProfile(), QStringLiteral("car"));

}

void MapViewTest::inheritsMeasurementProfileOnGapInsertion()
{
    const QPointF insertedBoundary(24.025, 57);
    MeasureRoute profileGap;
    QVERIFY(appendEquallySpacedPoints(profileGap, 6));
    profileGap.setSelectedIndex(2);
    QVERIFY(profileGap.setRoutingProfile(QStringLiteral("car"), MeasureRoute::IncomingLeg));
    QVERIFY(profileGap.editPoint(2, MeasureRoute::SplitAfter));
    QVERIFY(profileGap.addAfter(2, insertedBoundary));
    profileGap.setSelectedIndex(2);
    QVERIFY(profileGap.setRoutingProfile({}, MeasureRoute::IncomingLeg));
    QVERIFY(profileGap.hasRoutedLegs()); // New outgoing leg inherits the previous incoming profile.
    QVERIFY(profileGap.setRoutingProfile({}, MeasureRoute::OutgoingLeg));
    QVERIFY(!profileGap.hasRoutedLegs());
    QVERIFY(profileGap.undo());
    QVERIFY(profileGap.hasRoutedLegs());
    MeasureRoute addBeforeGap;
    QVERIFY(appendEquallySpacedPoints(addBeforeGap, 6));
    addBeforeGap.setSelectedIndex(2);
    QVERIFY(addBeforeGap.setRoutingProfile(QStringLiteral("car"), MeasureRoute::IncomingLeg));
    QVERIFY(addBeforeGap.setRoutingProfile(QStringLiteral("car"), MeasureRoute::OutgoingLeg));
    QVERIFY(addBeforeGap.editPoint(2, MeasureRoute::SplitAfter));
    const auto gapPaths = addBeforeGap.paths();
    QVERIFY(addBeforeGap.addBefore(2, {24.015, 57}));
    addBeforeGap.setSelectedIndex(2);
    QVERIFY(addBeforeGap.setRoutingProfile({}, MeasureRoute::IncomingLeg));
    QVERIFY(!addBeforeGap.hasRoutedLegs());
    QVERIFY(addBeforeGap.undo());
    QVERIFY(addBeforeGap.undo());
    QCOMPARE(addBeforeGap.paths(), gapPaths);

}

void MapViewTest::reordersAndReversesTerminalMeasurementGaps()
{
    // Create a terminal gap in memory by reversing a one-point first segment.
    // Android removes a final gap at export, so do not assert disk persistence.
    MeasureRoute addBeforeTerminalGap;
    QVERIFY(appendEquallySpacedPoints(addBeforeTerminalGap, 4));
    addBeforeTerminalGap.setSelectedIndex(1);
    QVERIFY(addBeforeTerminalGap.setRoutingProfile(QStringLiteral("car"), MeasureRoute::OutgoingLeg));
    QVERIFY(addBeforeTerminalGap.editPoint(2, MeasureRoute::SplitBefore));
    QVERIFY(addBeforeTerminalGap.removePoint(0));
    QVERIFY(addBeforeTerminalGap.reverse());
    const auto terminalPaths = addBeforeTerminalGap.paths();
    QVERIFY(addBeforeTerminalGap.addBefore(2, {24.015, 57}));
    QVERIFY(!addBeforeTerminalGap.hasRoutedLegs());
    QVERIFY(addBeforeTerminalGap.undo());
    QCOMPARE(addBeforeTerminalGap.paths(), terminalPaths);
    QVERIFY(addBeforeTerminalGap.redo());
    QVERIFY(!addBeforeTerminalGap.hasRoutedLegs());

    MeasureRoute terminalGap;
    QVERIFY(appendEquallySpacedPoints(terminalGap, 7));
    QVERIFY(terminalGap.editPoint(3, MeasureRoute::SplitAfter));
    QVERIFY(terminalGap.removePoint(6));
    QVERIFY(terminalGap.removePoint(5));
    QVERIFY(terminalGap.reorderPoint(3, 4));
    QCOMPARE(terminalGap.paths().size(), 1);
    QVERIFY(terminalGap.undo());
    QCOMPARE(terminalGap.paths().size(), 2);
    QVERIFY(terminalGap.redo());
    QVERIFY(terminalGap.append({25, 57}));
    QCOMPARE(terminalGap.paths().size(), 2);
    QVERIFY(terminalGap.undo());
    QVERIFY(terminalGap.reverse());
    QVERIFY(terminalGap.reverse());
    auto terminalSaved = terminalGap.toGpx();
    QVERIFY(terminalSaved);
    MeasureRoute terminalReloaded;
    QVERIFY(terminalReloaded.load(*terminalSaved));
    QVERIFY(terminalReloaded.append({25, 57}));
    QCOMPARE(terminalReloaded.paths().size(), 1);
    QVERIFY(terminalGap.append({25, 57}));
    QCOMPARE(terminalGap.paths().size(), 1);
    MeasureRoute pendingReverse;
    QVERIFY(appendEquallySpacedPoints(pendingReverse, 4));
    QVERIFY(pendingReverse.editPoint(3, MeasureRoute::NewSegment));
    QVERIFY(pendingReverse.reverse());
    QVERIFY(!pendingReverse.startingSegment());
    QVERIFY(pendingReverse.undo());
    QVERIFY(pendingReverse.startingSegment());
    QVERIFY(pendingReverse.redo());
    QVERIFY(!pendingReverse.startingSegment());
    QVERIFY(pendingReverse.append({25, 57}));
    QCOMPARE(pendingReverse.paths().size(), 1);
}

void MapViewTest::reversesMeasurementSegmentsWithUnavailableRouter()
{
    // Reversal must relocate segment boundaries without joining the gaps.
    MeasureRoute segmented;
    QVERIFY(appendEquallySpacedPoints(segmented, 6));
    QVERIFY(segmented.editPoint(2, MeasureRoute::SplitAfter));
    const auto segmentedOriginal = segmented.points();
    const auto originalPaths = segmented.paths();
    const auto originalDistance = segmented.distanceMeters();
    QVERIFY(segmented.reverse());
    QCOMPARE(segmented.paths().size(), 2);
    QCOMPARE(segmented.paths().first().toList(), QVariantList({segmentedOriginal.at(5), segmentedOriginal.at(4), segmentedOriginal.at(3)}));
    QCOMPARE(segmented.paths().last().toList(), QVariantList({segmentedOriginal.at(2), segmentedOriginal.at(1), segmentedOriginal.at(0)}));
    QVERIFY(qAbs(segmented.distanceMeters() - originalDistance) < 0.001);
    const auto reversedDocument = segmented.toGpx();
    QVERIFY(reversedDocument);
    QCOMPARE(reversedDocument->tracks.size(), 1);
    QVERIFY(reversedDocument->tracks.first());
    QCOMPARE(reversedDocument->tracks.first()->segments.size(), 2);
    MeasureRoute reopenedReversed;
    QVERIFY(reopenedReversed.load(*reversedDocument));
    QCOMPARE(reopenedReversed.paths(), segmented.paths());
    QVERIFY(segmented.undo());
    QCOMPARE(segmented.paths(), originalPaths);
    QVERIFY(segmented.redo());
    QCOMPARE(segmented.paths(), reopenedReversed.paths());

    // A mixed route requiring an unavailable router must not export partial data.
    QVERIFY(segmented.setRoutingProfile(QStringLiteral("car"), MeasureRoute::NewPoints));
    QVERIFY(segmented.append({24.1, 57}));
    QVERIFY(segmented.hasRoutedLegs());
    QVERIFY(!segmented.routingError().isEmpty());
    QVERIFY(!segmented.toGpx());
    QVERIFY(segmented.undo());
    QVERIFY(!segmented.hasRoutedLegs());
    QVERIFY(segmented.toGpx());
}

void MapViewTest::removesSingletonMiddleMeasurementSegment()
{
    MeasureRoute route;
    QVERIFY(appendEquallySpacedPoints(route, 7));
    const auto original = route.points();
    QVERIFY(route.editPoint(1, MeasureRoute::SplitAfter));
    QVERIFY(route.editPoint(4, MeasureRoute::SplitAfter));
    const auto threeSegments = route.paths();
    QCOMPARE(threeSegments.size(), 3);
    QVERIFY(route.removePoint(3));
    QVERIFY(route.removePoint(3));
    const auto singleton = route.paths();
    QCOMPARE(singleton.size(), 3);
    QCOMPARE(singleton.at(0).toList(), original.sliced(0, 2));
    QCOMPARE(singleton.at(1).toList(), original.sliced(2, 1));
    QCOMPARE(singleton.at(2).toList(), original.sliced(5, 2));
    // Removing a gap owner whose predecessor already owns a gap collapses
    // the empty middle segment; Android keeps the predecessor's gap.
    QVERIFY(route.removePoint(2));
    const auto collapsed = route.paths();
    QCOMPARE(collapsed.size(), 2);
    QCOMPARE(collapsed.at(0).toList(), original.sliced(0, 2));
    QCOMPARE(collapsed.at(1).toList(), original.sliced(5, 2));
    QVERIFY(route.undo());
    QCOMPARE(route.paths(), singleton);
    QVERIFY(route.redo());
    QCOMPARE(route.paths(), collapsed);
}

void MapViewTest::persistsReorderedMeasurementGaps()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    MeasureRoute route;
    QVERIFY(appendEquallySpacedPoints(route, 5));
    const auto original = route.points();
    QVERIFY(route.editPoint(4, MeasureRoute::NewSegment));
    QVERIFY(route.startingSegment());
    QVERIFY(route.reorderPoint(4, 1));
    QCOMPARE(route.paths().size(), 2);
    QCOMPARE(route.paths().first().toList(), (QVariantList{original.at(0), original.at(4)}));
    QVERIFY(route.undo());
    QVERIFY(route.startingSegment());
    QVERIFY(route.redo());
    const auto savedPaths = route.paths();
    const auto exported = route.toGpx();
    QVERIFY(exported);
    {
        Tracks tracks(directory.path());
        QVERIFY2(tracks.saveRoute(*exported, QStringLiteral("Reordered"), true), qPrintable(tracks.error()));
    }
    {
        Tracks tracks(directory.path());
        const auto document = tracks.document(0);
        QVERIFY(document);
        MeasureRoute reopened;
        QVERIFY(reopened.load(*document));
        QCOMPARE(reopened.paths(), savedPaths);
        QVERIFY(reopened.append({25, 57}));
        QCOMPARE(reopened.paths().size(), 2);
    }
    QVERIFY(route.reorderPoint(1, 4));
    QCOMPARE(route.paths().size(), 1);
    QVERIFY(route.append({25, 57}));
    QCOMPARE(route.paths().size(), 2);
    QVERIFY(route.undo());
    const auto terminal = route.toGpx();
    QVERIFY(terminal);
    const QTemporaryDir terminalDirectory;
    QVERIFY(terminalDirectory.isValid());
    {
        Tracks tracks(terminalDirectory.path());
        QVERIFY2(tracks.saveRoute(*terminal, QStringLiteral("Terminal"), true), qPrintable(tracks.error()));
    }
    {
        const auto files = QDir(terminalDirectory.path()).entryList({QStringLiteral("*.gpx")}, QDir::Files);
        QCOMPARE(files.size(), 1);
        QFile file(QDir(terminalDirectory.path()).filePath(files.first()));
        QVERIFY(file.open(QIODevice::ReadOnly));
        QVERIFY(!file.readAll().contains(">gap<"));
        Tracks tracks(terminalDirectory.path());
        const auto document = tracks.document(0);
        QVERIFY(document);
        MeasureRoute reopened;
        QVERIFY(reopened.load(*document));
        QVERIFY(reopened.append({25, 57}));
        QCOMPARE(reopened.paths().size(), 1);
    }
}
