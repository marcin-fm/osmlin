#include <OsmAndCore/QtExtensions.h>

#include "MapViewTest.h"
#include "routing/MeasureRoute.h"

#include <QDateTime>
#include <QTemporaryDir>
#include <QTimeZone>
#include <QtTest>

#include <OsmAndCore/GpxDocument.h>

void MapViewTest::appliesMeasurementProfileScopeAndUndoRedo()
{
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
