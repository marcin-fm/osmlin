#include <OsmAndCore/QtExtensions.h>

#include "MapViewTest.h"
#include "routing/MeasureRoute.h"

#include <QFile>
#include <QTemporaryDir>
#include <QtTest>

#include <OsmAndCore/GpxDocument.h>

void MapViewTest::preservesMissingTimesWhenEditingMeasuredTrack()
{
    const QPointF start(24.159547, 56.92607);
    const QPointF finish(24.169659, 56.923128);
    const QList<QPointF> observed{start, {24.164, 56.925}, finish};
    OsmAnd::GpxDocument untimed;
    auto untimedTrack = std::make_shared<OsmAnd::GpxDocument::Track>();
    auto untimedSegment = std::make_shared<OsmAnd::GpxDocument::TrkSegment>();
    for (const auto &coordinate : observed) {
        auto point = std::make_shared<OsmAnd::GpxDocument::WptPt>();
        point->position = {coordinate.y(), coordinate.x()};
        untimedSegment->points.append(point);
    }
    untimedTrack->segments.append(untimedSegment);
    untimed.tracks.append(untimedTrack);
    // Editing a track without times must not invent timestamps in the GPX
    // written to disk, including for newly inserted points.
    MeasureRoute untimedEdited;
    QVERIFY(untimedEdited.load(untimed));
    QVERIFY(untimedEdited.movePoint(0, {observed.first().x() + 0.0001, observed.first().y()}));
    QVERIFY(untimedEdited.addAfter(0, {observed.first().x() + 0.0002, observed.first().y()}));
    QVERIFY(untimedEdited.undo());
    QVERIFY(untimedEdited.redo());
    const auto editedUntimedGpx = untimedEdited.toGpx();
    QVERIFY(editedUntimedGpx);
    QCOMPARE(editedUntimedGpx->tracks.first()->segments.first()->points.size(), observed.size() + 1);
    QTemporaryDir editedUntimedDirectory;
    QVERIFY(editedUntimedDirectory.isValid());
    const auto editedUntimedPath = editedUntimedDirectory.filePath(QStringLiteral("edited-untimed.gpx"));
    QVERIFY(editedUntimedGpx->saveTo(editedUntimedPath, QStringLiteral("OsmAndRouterV2")));
    QFile editedUntimedFile(editedUntimedPath);
    QVERIFY(editedUntimedFile.open(QIODevice::ReadOnly));
    QVERIFY(!editedUntimedFile.readAll().contains("<time>"));
    const auto editedUntimedReloaded = OsmAnd::GpxDocument::loadFrom(editedUntimedPath);
    QVERIFY(editedUntimedReloaded);
    const auto editedUntimedPoints = editedUntimedReloaded->tracks.first()->segments.first()->points;
    QCOMPARE(editedUntimedPoints.size(), observed.size() + 1);
    for (const auto &point : editedUntimedPoints)
        QVERIFY(!point->timestamp.isValid());
    for (const auto &point : untimedSegment->points)
        QVERIFY(!point->timestamp.isValid());
}
