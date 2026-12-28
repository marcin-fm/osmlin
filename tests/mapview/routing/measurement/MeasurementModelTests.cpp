#include <OsmAndCore/QtExtensions.h>

#include "MapViewTest.h"
#include "MeasurementSegmentTest.h"
#include "routing/measurement/MeasureRoute.h"

#include <QDateTime>
#include <QFile>
#include <QTemporaryDir>
#include <QTimeZone>
#include <QtTest>

#include <OsmAndCore/GpxDocument.h>

static bool loadMeasurementWithTimes(MeasureRoute &route, const QList<QDateTime> &timestamps)
{
    OsmAnd::GpxDocument document;
    auto track = std::make_shared<OsmAnd::GpxDocument::Track>();
    auto segment = std::make_shared<OsmAnd::GpxDocument::TrkSegment>();
    for (qsizetype i = 0; i < timestamps.size(); ++i) {
        auto point = std::make_shared<OsmAnd::GpxDocument::WptPt>();
        point->position = {57., 24. + i * .01};
        point->timestamp = timestamps.at(i);
        segment->points.append(point);
    }
    track->segments.append(segment);
    document.tracks.append(track);
    return route.load(document);
}

static void preservesReentrantMeasurementEditHistory()
{
    const QPointF a(24, 57), b(25, 57), c(26, 57);
    MeasureRoute route;
    QVERIFY(route.append(a));
    QList<QVariantList> observations;
    bool reenter = true;
    bool nestedResult = false;
    QObject::connect(&route, &MeasureRoute::changed, &route, [&] {
        observations.append(route.points());
        if (reenter) {
            reenter = false;
            nestedResult = route.append(c);
        }
    });

    QVERIFY(route.append(b));
    QVERIFY(nestedResult);
    QCOMPARE(observations, (QList<QVariantList>{{a}, {a}, {a, c}, {a, b}}));
    observations.clear();
    QVERIFY(route.undo());
    QCOMPARE(observations, (QList<QVariantList>{{a, b}, {a, c}}));
    QVERIFY(route.redo());
    QCOMPARE(route.points(), (QVariantList{a, b}));
}

void MapViewTest::appliesMeasurementProfileScopeAndUndoRedo()
{
    preservesReentrantMeasurementEditHistory();
    MeasureRoute finalMode;
    for (int i = 0; i < 4; ++i)
        QVERIFY(finalMode.append({24 + i * .01, 57}));
    QVERIFY(finalMode.setRoutingProfile(QStringLiteral("car"), MeasureRoute::EntireRoute));
    QVERIFY(finalMode.setRoutingProfile(QStringLiteral("bicycle"), MeasureRoute::NewPoints));
    finalMode.setSelectedIndex(2);
    QVERIFY(finalMode.setRoutingProfile(QStringLiteral("pedestrian"), MeasureRoute::BeforePoint));
    QCOMPARE(finalMode.routingProfile(), QStringLiteral("car"));
    QVERIFY(finalMode.undo());
    QCOMPARE(finalMode.routingProfile(), QStringLiteral("bicycle"));
    QVERIFY(finalMode.redo());
    QCOMPARE(finalMode.routingProfile(), QStringLiteral("car"));
}

void MapViewTest::preservesMeasurementEpochAndMissingTimestamps()
{
    // Android uses zero as the absent-time sentinel, even if a GPX parser
    // represents that instant as a valid date. Any nonzero time still counts.
    OsmAnd::GpxDocument epochDocument;
    auto epochTrack = std::make_shared<OsmAnd::GpxDocument::Track>();
    auto epochSegment = std::make_shared<OsmAnd::GpxDocument::TrkSegment>();
    const auto epoch = QDateTime::fromMSecsSinceEpoch(0, QTimeZone::utc());
    const QList<QPointF> observed{{24.159547, 56.92607}, {24.164, 56.925}, {24.169659, 56.923128}};
    for (const auto &coordinate : observed) {
        auto point = std::make_shared<OsmAnd::GpxDocument::WptPt>();
        point->position = {coordinate.y(), coordinate.x()};
        point->timestamp = epoch;
        epochSegment->points.append(point);
    }
    epochTrack->segments.append(epochSegment);
    epochDocument.tracks.append(epochTrack);
    MeasureRoute epochRoute;
    QVERIFY(epochRoute.load(epochDocument));
    QVERIFY(!epochRoute.approximationWarningNeeded());
    // Keep an explicit epoch timestamp distinct from an absent timestamp
    // through native GPX serialization and reopening the measurement editor.
    epochSegment->points[1]->timestamp = QDateTime();
    QVERIFY(epochRoute.load(epochDocument));
    const auto epochExport = epochRoute.toGpx();
    QVERIFY(epochExport);
    QTemporaryDir epochDirectory;
    QVERIFY(epochDirectory.isValid());
    const auto epochPath = epochDirectory.filePath(QStringLiteral("epoch-and-missing.gpx"));
    QVERIFY(epochExport->saveTo(epochPath, QStringLiteral("OsmAndRouterV2")));
    const auto epochReloaded = OsmAnd::GpxDocument::loadFrom(epochPath);
    QVERIFY(epochReloaded);
    QCOMPARE(epochReloaded->tracks.size(), 1);
    QCOMPARE(epochReloaded->tracks.first()->segments.size(), 1);
    const auto epochPoints = epochReloaded->tracks.first()->segments.first()->points;
    QCOMPARE(epochPoints.size(), 3);
    QCOMPARE(epochPoints.at(0)->timestamp, epoch);
    QVERIFY(!epochPoints.at(1)->timestamp.isValid());
    QCOMPARE(epochPoints.at(2)->timestamp, epoch);
    MeasureRoute reopenedEpoch;
    QVERIFY(reopenedEpoch.load(*epochReloaded));
    QVERIFY(!reopenedEpoch.approximationWarningNeeded());
    const auto epochReexport = reopenedEpoch.toGpx();
    QVERIFY(epochReexport);
    QCOMPARE(epochReexport->tracks.size(), 1);
    QCOMPARE(epochReexport->tracks.first()->segments.size(), 1);
    const auto reexportedEpochPoints = epochReexport->tracks.first()->segments.first()->points;
    QCOMPARE(reexportedEpochPoints.size(), 3);
    QCOMPARE(reexportedEpochPoints.at(0)->timestamp, epoch);
    QVERIFY(!reexportedEpochPoints.at(1)->timestamp.isValid());
    QCOMPARE(reexportedEpochPoints.at(2)->timestamp, epoch);
    auto beforeEpoch = std::make_shared<OsmAnd::GpxDocument::WptPt>();
    beforeEpoch->position = epochSegment->points.last()->position;
    beforeEpoch->timestamp = epoch.addMSecs(-1);
    epochSegment->points.last() = beforeEpoch;
    QVERIFY(epochRoute.load(epochDocument));
    QVERIFY(epochRoute.approximationWarningNeeded());
}

void MapViewTest::restrictsMeasurementScopesRegardlessOfTimestamps()
{
    for (const bool timed : {false, true}) {
        QList<QDateTime> timestamps(3);
        if (timed) {
            for (int i = 0; i < 3; ++i)
                timestamps[i] = QDateTime::fromMSecsSinceEpoch(1000 + i, QTimeZone::utc());
        }
        MeasureRoute route;
        QVERIFY(loadMeasurementWithTimes(route, timestamps));
        route.setSelectedIndex(1);
        const auto points = route.points();
        const auto paths = route.paths();
        QVERIFY(route.pointRoutingRestricted());
        QCOMPARE(route.approximationWarningNeeded(), timed);
        for (const auto scope : {MeasureRoute::BeforePoint, MeasureRoute::AfterPoint,
                                 MeasureRoute::IncomingLeg, MeasureRoute::OutgoingLeg}) {
            QVERIFY(!route.setRoutingProfile(QStringLiteral("car"), scope));
            QCOMPARE(route.points(), points);
            QCOMPARE(route.paths(), paths);
        }
        if (!timed) {
            QVERIFY(!route.connectTrackStraight());
            QVERIFY(route.pointRoutingRestricted());
            QVERIFY(!route.approximationWarningNeeded());
            continue;
        }
        QVERIFY(route.connectTrackStraight());
        QVERIFY(!route.pointRoutingRestricted());
        QVERIFY(!route.approximationWarningNeeded());
        QCOMPARE(route.points(), points);
        QCOMPARE(route.paths(), paths);
        QVERIFY(route.undo());
        QVERIFY(route.pointRoutingRestricted());
        QCOMPARE(route.approximationWarningNeeded(), timed);
    }
}

void MapViewTest::updatesMixedTimeMeasurementWarningOnRemoval()
{
    const auto timestamp = QDateTime::fromMSecsSinceEpoch(1, QTimeZone::utc());
    MeasureRoute route;
    QVERIFY(loadMeasurementWithTimes(route, {{}, {}, {}, timestamp}));
    route.setSelectedIndex(1);
    const auto original = route.points();
    QVERIFY(route.pointRoutingRestricted());
    QVERIFY(route.approximationWarningNeeded());
    QVERIFY(!route.setRoutingProfile(QStringLiteral("car"), MeasureRoute::BeforePoint));
    QVERIFY(!route.setRoutingProfile(QStringLiteral("car"), MeasureRoute::AfterPoint));

    // Removing the only timed point removes the warning, not the restriction.
    QVERIFY(route.removePoint(3));
    QVERIFY(route.pointRoutingRestricted());
    QVERIFY(!route.approximationWarningNeeded());
    QVERIFY(!route.setRoutingProfile(QStringLiteral("car"), MeasureRoute::BeforePoint));
    QVERIFY(!route.setRoutingProfile(QStringLiteral("car"), MeasureRoute::AfterPoint));
    QVERIFY(route.undo());
    QCOMPARE(route.points(), original);
    QVERIFY(route.pointRoutingRestricted());
    QVERIFY(route.approximationWarningNeeded());
    QVERIFY(route.redo());
    QVERIFY(route.pointRoutingRestricted());
    QVERIFY(!route.approximationWarningNeeded());
}

void MapViewTest::keepsTerminalMeasurementGapAfterInsertion()
{
    const QPointF a(24, 57);
    const QPointF middle(24.5, 57);
    const QPointF b(25, 57);
    MeasureRoute terminalGap;
    QVERIFY(terminalGap.append(a));
    QVERIFY(terminalGap.append(middle));
    QVERIFY(terminalGap.editPoint(1, MeasureRoute::NewSegment));
    QVERIFY(terminalGap.append(b));
    QVERIFY(terminalGap.removePoint(2));
    QVERIFY(terminalGap.setRoutingProfile(QStringLiteral("car"), MeasureRoute::NewPoints));
    QVERIFY(terminalGap.addAfter(1, b));
    QCOMPARE(terminalGap.paths().size(), 2);
    QVERIFY(!terminalGap.hasRoutedLegs());
    QVERIFY(terminalGap.undo());
    QVERIFY(terminalGap.redo());
    QVERIFY(terminalGap.setRoutingProfile({}, MeasureRoute::NewPoints));
    QVERIFY(terminalGap.addAfter(2, {26, 57}));
    QCOMPARE(terminalGap.paths().size(), 2);
    QVERIFY(terminalGap.hasRoutedLegs());
}

void MapViewTest::inheritsMeasurementProfilesOnAddBefore()
{
    const QPointF a(24, 57);
    const QPointF b(25, 57);
    const QPointF middle(24.5, 57);
    // ADD_BEFORE copies the following point's outgoing profile, not the
    // incoming leg's profile. Clearing the original incoming leg must not
    // remove the new outgoing leg.
    MeasureRoute before;
    QVERIFY(before.append(a));
    QVERIFY(before.append(middle));
    QVERIFY(before.append(b));
    before.setSelectedIndex(1);
    QVERIFY(before.setRoutingProfile(QStringLiteral("car"), MeasureRoute::OutgoingLeg));
    const auto beforeFailure = before.points();
    QVERIFY(!before.addBefore(1, {200, 57}));
    QCOMPARE(before.points(), beforeFailure);
    QVERIFY(before.addBefore(1, {24.25, 57}));
    before.setSelectedIndex(2);
    QVERIFY(before.setRoutingProfile({}, MeasureRoute::OutgoingLeg));
    QVERIFY(before.hasRoutedLegs());
    before.setSelectedIndex(1);
    QVERIFY(before.setRoutingProfile({}, MeasureRoute::OutgoingLeg));
    QVERIFY(!before.hasRoutedLegs());
    QVERIFY(before.undo());
    QVERIFY(before.hasRoutedLegs());
    QVERIFY(before.undo());
    QVERIFY(before.hasRoutedLegs());
    QVERIFY(before.undo());
    QCOMPARE(before.points().size(), 3);
    QVERIFY(before.redo());
    QCOMPARE(before.points().size(), 4);
    QVERIFY(before.hasRoutedLegs());
}

void MeasurementSegmentTest::clearsIncomingProfileBeforeStraightPoint()
{
    const QPointF a(24, 57);
    const QPointF b(25, 57);
    const QPointF middle(24.5, 57);
    MeasureRoute straightFollowing;
    QVERIFY(straightFollowing.append(a));
    QVERIFY(straightFollowing.append(middle));
    QVERIFY(straightFollowing.append(b));
    straightFollowing.setSelectedIndex(1);
    QVERIFY(straightFollowing.setRoutingProfile(QStringLiteral("car"), MeasureRoute::IncomingLeg));
    QVERIFY(straightFollowing.addBefore(1, {24.25, 57}));
    straightFollowing.setSelectedIndex(1);
    QVERIFY(straightFollowing.setRoutingProfile({}, MeasureRoute::IncomingLeg));
    QVERIFY(!straightFollowing.hasRoutedLegs());
    QVERIFY(straightFollowing.undo());
    QVERIFY(straightFollowing.hasRoutedLegs());
}

void MeasurementSegmentTest::insertsBeforeStraightEndpoints()
{
    const QPointF a(24, 57);
    const QPointF b(25, 57);
    const QPointF middle(24.5, 57);
    // At either endpoint an existing straight following point still wins over
    // the active new-points mode; Android only falls back when no point exists.
    for (const int selected : {0, 2}) {
        MeasureRoute endpoint;
        QVERIFY(endpoint.append(a));
        QVERIFY(endpoint.append(middle));
        QVERIFY(endpoint.append(b));
        QVERIFY(endpoint.setRoutingProfile(QStringLiteral("car"), MeasureRoute::NewPoints));
        QVERIFY(endpoint.addBefore(selected, {24.25, 57}));
        QVERIFY(!endpoint.hasRoutedLegs());
        QVERIFY(endpoint.undo());
        QCOMPARE(endpoint.points().size(), 3);
        QVERIFY(endpoint.redo());
        QVERIFY(!endpoint.hasRoutedLegs());
    }
}

void MeasurementSegmentTest::inheritsFirstOutgoingProfile()
{
    const QPointF a(24, 57);
    const QPointF middle(24.5, 57);
    MeasureRoute firstRouted;
    QVERIFY(firstRouted.append(a));
    QVERIFY(firstRouted.append(middle));
    firstRouted.setSelectedIndex(0);
    QVERIFY(firstRouted.setRoutingProfile(QStringLiteral("car"), MeasureRoute::OutgoingLeg));
    QVERIFY(firstRouted.addBefore(0, {24.25, 57}));
    firstRouted.setSelectedIndex(1);
    QVERIFY(firstRouted.setRoutingProfile({}, MeasureRoute::OutgoingLeg));
    QVERIFY(firstRouted.hasRoutedLegs());
    firstRouted.setSelectedIndex(0);
    QVERIFY(firstRouted.setRoutingProfile({}, MeasureRoute::OutgoingLeg));
    QVERIFY(!firstRouted.hasRoutedLegs());
}

void MapViewTest::inheritsMeasurementProfilesFromImportedRoute()
{
    // Explicit route import retains the final control point's profile. A new
    // point before it must use that profile even when the incoming leg is flat.
    QTemporaryDir importedDirectory;
    QVERIFY(importedDirectory.isValid());
    const auto importedPath = importedDirectory.filePath(QStringLiteral("final-profile.gpx"));
    QFile importedFile(importedPath);
    QVERIFY(importedFile.open(QIODevice::WriteOnly));
    const QByteArray importedGpx = R"(<?xml version="1.0" encoding="UTF-8"?>
<gpx version="1.1" creator="OsmAndRouterV2" xmlns="http://www.topografix.com/GPX/1/1" xmlns:osmand="https://osmand.net">
<rte><rtept lat="57" lon="24"/><rtept lat="57" lon="24.5"><extensions><osmand:profile>car</osmand:profile></extensions></rtept></rte>
</gpx>)";
    QCOMPARE(importedFile.write(importedGpx), qint64(importedGpx.size()));
    importedFile.close();
    const auto importedDocument = OsmAnd::GpxDocument::loadFrom(importedPath);
    QVERIFY(importedDocument);
    MeasureRoute importedFinal;
    QVERIFY(importedFinal.load(*importedDocument, -1, 0));
    QCOMPARE(importedFinal.points().size(), 2);
    QVERIFY(!importedFinal.hasRoutedLegs());
    QVERIFY(importedFinal.addBefore(1, {24.25, 57}));
    QVERIFY(importedFinal.hasRoutedLegs());
    importedFinal.setSelectedIndex(1);
    QVERIFY(importedFinal.setRoutingProfile({}, MeasureRoute::OutgoingLeg));
    QVERIFY(!importedFinal.hasRoutedLegs());
    QVERIFY(importedFinal.undo());
    QVERIFY(importedFinal.hasRoutedLegs());
    QVERIFY(importedFinal.undo());
    QCOMPARE(importedFinal.points().size(), 2);
    QVERIFY(importedFinal.redo());
    QVERIFY(importedFinal.hasRoutedLegs());
}

void MapViewTest::inheritsMeasurementProfileOnAddAfter()
{
    const QPointF a(24, 57);
    const QPointF b(25, 57);
    const QPointF middle(24.5, 57);
    // Add after inherits the final point's profile; ordinary append uses the
    // editing mode, which can differ from the final point's profile.
    MeasureRoute afterLast;
    QVERIFY(afterLast.append(a));
    QVERIFY(afterLast.append(middle));
    QVERIFY(afterLast.setRoutingProfile(QStringLiteral("car"), MeasureRoute::NewPoints));
    QVERIFY(afterLast.addAfter(1, b));
    QVERIFY(!afterLast.hasRoutedLegs());
    QCOMPARE(afterLast.routingProfile(), QStringLiteral("car"));
    QVERIFY(afterLast.undo());
    QCOMPARE(afterLast.points().size(), 2);
    QVERIFY(afterLast.redo());
    QVERIFY(!afterLast.hasRoutedLegs());
    QVERIFY(afterLast.undo());
    QVERIFY(afterLast.append(b));
    QVERIFY(afterLast.hasRoutedLegs());
}
