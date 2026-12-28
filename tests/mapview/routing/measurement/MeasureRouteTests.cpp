#include <OsmAndCore/QtExtensions.h>

#include "EmbeddedRouteChecks.h"
#include "MapViewTest.h"
#include "mapview/CheckedTouch.h"
#include "mapview/TestSupport.h"
#include "mapview/MainWindow.h"
#include "map/MapView.h"
#include "tracks/Tracks.h"
#include "routing/measurement/MeasureRoute.h"

#include <QAccessible>
#include <QDateTime>
#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QTemporaryDir>
#include <QTimeZone>
#include <QtMath>
#include <QtTest>

#include <OsmAndCore/GpxDocument.h>
#include <algorithm>
#include <cmath>

using namespace MapViewTestSupport;

namespace
{
std::shared_ptr<OsmAnd::GpxDocument::TrkSegment> makeSegment(
    const QList<QPointF> &coordinates, const QDateTime &timestamp = {})
{
    auto segment = std::make_shared<OsmAnd::GpxDocument::TrkSegment>();
    for (const auto &coordinate : coordinates) {
        auto point = std::make_shared<OsmAnd::GpxDocument::WptPt>();
        point->position = {coordinate.y(), coordinate.x()};
        point->timestamp = timestamp;
        segment->points.append(point);
    }
    return segment;
}

using Document = std::shared_ptr<OsmAnd::GpxDocument>;
using Segment = std::shared_ptr<OsmAnd::GpxDocument::TrkSegment>;
using Controls = std::shared_ptr<OsmAnd::GpxDocument::Route>;

void ignoresEmptySegmentWhenEditing(
    const Document &relocated,
    const Segment &embedded,
    const Controls &embeddedControls,
    const QUrl &fixture)
{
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

void rollsBackAfterLaterLegFails(
    const Document &approximated,
    const Segment &embedded,
    const Controls &embeddedControls,
    const QUrl &fixture)
{
    // Put an independently verified routable leg before the relocated failing
    // segment, so failure cannot be mistaken for an early abort.
    const QTemporaryDir laterFailureDirectory;
    QVERIFY(laterFailureDirectory.isValid());
    Tracks laterFailureTracks(laterFailureDirectory.path());
    QVERIFY(laterFailureTracks.saveRoute(*approximated, QStringLiteral("Later failure"), true));
    const auto laterFailureDocument = std::const_pointer_cast<OsmAnd::GpxDocument>(laterFailureTracks.document(0));
    QVERIFY(laterFailureDocument);
    laterFailureDocument->tracks.first()->segments.append(embedded);
    laterFailureDocument->routes.append(embeddedControls);
    const auto firstControls = laterFailureDocument->routes.first()->points;
    QVERIFY(firstControls.size() >= 2);
    const auto positionOf = [](const auto &point) {
        return QPointF(point->position.longitude, point->position.latitude);
    };
    for (qsizetype i = 0; i + 1 < firstControls.size(); ++i) {
        const auto profile = firstControls[i]->getValues().value(QStringLiteral("profile")).toString();
        QVERIFY(!profile.isEmpty());
        const auto firstLeg = RouteProvider::snapMeasurementLeg({fixture}, positionOf(firstControls[i]),
                                                                 positionOf(firstControls[i + 1]), profile, {}, {});
        QVERIFY2(firstLeg.error.isEmpty(), qPrintable(firstLeg.error));
        QVERIFY(firstLeg.points.size() >= 2);
    }
    const auto failedLeg = RouteProvider::snapMeasurementLeg({fixture}, positionOf(embeddedControls->points[0]),
                                                              positionOf(embeddedControls->points[1]),
                                                              QStringLiteral("bicycle"), {}, {});
    QVERIFY(!failedLeg.error.isEmpty() || failedLeg.points.size() < 2);
    MeasureRoute laterFailure;
    laterFailure.setRoutingMaps({fixture});
    QVERIFY(laterFailure.load(*laterFailureDocument));
    const auto beforeLaterFailure = laterFailure.paths();
    QVERIFY(laterFailure.toGpx());
    QVERIFY(laterFailure.recalculateAll());
    QTRY_VERIFY_WITH_TIMEOUT(!laterFailure.calculating(), 30000);
    QVERIFY(!laterFailure.recalculationError().isEmpty());
    QCOMPARE(laterFailure.paths(), beforeLaterFailure);
    QVERIFY(laterFailure.toGpx());
}

void retainsMatchedTailWithoutMaps(
    MeasureRoute &mixedSaved,
    const QVariantList &mixedAppliedPaths,
    const Document &mixedExport,
    const QVariant &embeddedPath)
{
    // Starting another segment must preserve the recently matched route and
    // its export metadata, even without the original offline map.
    const auto matchedPath = mixedAppliedPaths.last();
    const auto matchedParts = mixedExport->tracks.first()->segments.last()->routeSegments.size();
    QVERIFY(matchedParts > 0);
    mixedSaved.setRoutingMaps({});
    QVERIFY(mixedSaved.editPoint(mixedSaved.points().size() - 1, MeasureRoute::NewSegment));
    QCOMPARE(mixedSaved.paths().last(), matchedPath);
    QVERIFY(mixedSaved.append({0.005, 0.005}));
    QCOMPARE(mixedSaved.paths().at(1), matchedPath);
    const auto editedMixed = mixedSaved.toGpx();
    QVERIFY2(editedMixed, qPrintable(mixedSaved.routingError()));
    QCOMPARE(editedMixed->tracks.first()->segments.size(), 3);
    QCOMPARE(editedMixed->tracks.first()->segments.at(1)->routeSegments.size(), matchedParts);
    QVERIFY(mixedSaved.undo());
    QCOMPARE(mixedSaved.paths(), mixedAppliedPaths);
    QVERIFY(mixedSaved.redo());
    QCOMPARE(mixedSaved.paths().at(1), matchedPath);
    QVERIFY(mixedSaved.undo());
    QVERIFY(mixedSaved.undo());
    QVERIFY(mixedSaved.undo());
    QCOMPARE(mixedSaved.paths().first(), embeddedPath);
    QVERIFY(mixedSaved.redo());
    QCOMPARE(mixedSaved.paths(), mixedAppliedPaths);
}

template<typename Segments>
void checksMatchedTimestamps(const Segments &partialSegments)
{
    const auto &generated = partialSegments.last()->points;
    QVERIFY(generated.size() > 2);
    bool advanced = false;
    for (qsizetype i = 1; i < generated.size(); ++i) {
        const auto &a = generated.at(i - 1);
        const auto &b = generated.at(i);
        QVERIFY(a->timestamp.isValid());
        QVERIFY(b->timestamp.isValid());
        // Use Android MapUtils' haversine radius independently of the exporter.
        const auto lat = qDegreesToRadians(b->position.latitude - a->position.latitude);
        const auto lon = qDegreesToRadians(b->position.longitude - a->position.longitude);
        const double h = std::pow(std::sin(lat / 2), 2)
            + std::cos(qDegreesToRadians(a->position.latitude))
                * std::cos(qDegreesToRadians(b->position.latitude)) * std::pow(std::sin(lon / 2), 2);
        const double distance = 2 * 6372800.0 * std::asin(std::sqrt(std::clamp(h, 0.0, 1.0)));
        const auto duration = a->speed > 0 ? qint64(distance / a->speed * 1000.0) : 0;
        QCOMPARE(a->timestamp.msecsTo(b->timestamp), duration);
        advanced |= duration > 0;
    }
    QVERIFY(advanced);
}

template<typename Segments>
void retainsGeometryAfterPlainSegmentEdit(const Document &partialGpx, const Segments &partialSegments)
{
    // Editing the unrelated plain segment after reopening must retain the
    // matched segment's geometry and embedded routing metadata.
    MeasureRoute reopenedPartial;
    QVERIFY(reopenedPartial.load(*partialGpx));
    const auto matchedPathBeforeEdit = reopenedPartial.paths().last();
    QVERIFY(reopenedPartial.movePoint(0, {0.001, 0.001}));
    QCOMPARE(reopenedPartial.paths().last(), matchedPathBeforeEdit);
    const auto editedReopened = reopenedPartial.toGpx();
    QVERIFY(editedReopened);
    const auto retainedSegment = editedReopened->tracks.last()->segments.last();
    QCOMPARE(retainedSegment->routeSegments.size(), partialSegments.last()->routeSegments.size());
    QCOMPARE(retainedSegment->routeTypes.size(), partialSegments.last()->routeTypes.size());
    QCOMPARE(retainedSegment->points.size(), partialSegments.last()->points.size());
    for (qsizetype i = 0; i < retainedSegment->points.size(); ++i) {
        QCOMPARE(retainedSegment->points.at(i)->position.latitude, partialSegments.last()->points.at(i)->position.latitude);
        QCOMPARE(retainedSegment->points.at(i)->position.longitude, partialSegments.last()->points.at(i)->position.longitude);
    }
}

void leavesMissingStartTimeUnset(
    const Document &recorded,
    const Segment &recordedSegment,
    const QDateTime &recordedTime,
    const QUrl &fixture)
{
    // Missing source time must remain missing rather than acquire an epoch value.
    for (const auto &time : {QDateTime(), QDateTime::fromMSecsSinceEpoch(0, QTimeZone::utc())}) {
        recordedSegment->points.first()->timestamp = time;
        MeasureRoute untimedStart;
        untimedStart.setRoutingMaps({fixture});
        QVERIFY(untimedStart.load(*recorded));
        QVERIFY(untimedStart.previewApproximation(QStringLiteral("car"), 100));
        QTRY_VERIFY_WITH_TIMEOUT(!untimedStart.approximating(), 30000);
        QVERIFY2(untimedStart.approximationPreview(), qPrintable(untimedStart.approximationError()));
        QVERIFY(untimedStart.applyApproximation());
        const auto untimedGpx = untimedStart.toGpx();
        QVERIFY(untimedGpx);
        for (const auto &point : untimedGpx->tracks.first()->segments.last()->points)
            QVERIFY(!point->timestamp.isValid());
    }
    recordedSegment->points.first()->timestamp = recordedTime;
}

void roundTripsPlainAndRoutedSegments(const Document &mixedApplied, const Segment &uncoveredSegment)
{
    // A plain segment followed by a routed segment must survive serialization
    // and editor reload without confusing the controls for the two segments.
    QTemporaryDir mixedRoundtripDirectory;
    QVERIFY(mixedRoundtripDirectory.isValid());
    const auto mixedPath = mixedRoundtripDirectory.filePath(QStringLiteral("plain-routed.gpx"));
    QVERIFY(mixedApplied->saveTo(mixedPath, QStringLiteral("OsmAndRouterV2")));
    const auto mixedRoundtripReloaded = OsmAnd::GpxDocument::loadFrom(mixedPath);
    QVERIFY(mixedRoundtripReloaded);
    QCOMPARE(mixedRoundtripReloaded->tracks.first()->segments.size(), 2);
    QCOMPARE(mixedRoundtripReloaded->tracks.first()->segments.first()->points.size(), uncoveredSegment->points.size());
    QVERIFY(mixedRoundtripReloaded->tracks.first()->segments.first()->routeSegments.isEmpty());
    QVERIFY(!mixedRoundtripReloaded->tracks.first()->segments.last()->routeSegments.isEmpty());
    MeasureRoute mixedReopened;
    QVERIFY(mixedReopened.load(*mixedRoundtripReloaded));
    QCOMPARE(mixedReopened.paths().size(), 2);
    const auto mixedReexport = mixedReopened.toGpx();
    QVERIFY(mixedReexport);
    QCOMPARE(mixedReexport->tracks.first()->segments.size(), 2);
    QCOMPARE(mixedReexport->tracks.first()->segments.first()->points.size(), uncoveredSegment->points.size());
    const auto reexportedRouted = mixedReexport->tracks.first()->segments.last();
    const auto diskRouted = mixedRoundtripReloaded->tracks.first()->segments.last();
    QVERIFY(!diskRouted->points.isEmpty());
    QCOMPARE(reexportedRouted->points.size(), diskRouted->points.size());
    for (qsizetype i = 0; i < diskRouted->points.size(); ++i) {
        QCOMPARE(reexportedRouted->points.at(i)->position.latitude, diskRouted->points.at(i)->position.latitude);
        QCOMPARE(reexportedRouted->points.at(i)->position.longitude, diskRouted->points.at(i)->position.longitude);
        QCOMPARE(reexportedRouted->points.at(i)->timestamp, diskRouted->points.at(i)->timestamp);
    }
    for (qsizetype i = 0; i < uncoveredSegment->points.size(); ++i) {
        QCOMPARE(mixedReexport->tracks.first()->segments.first()->points.at(i)->position.latitude,
                 uncoveredSegment->points.at(i)->position.latitude);
        QCOMPARE(mixedReexport->tracks.first()->segments.first()->points.at(i)->position.longitude,
                 uncoveredSegment->points.at(i)->position.longitude);
        QCOMPARE(mixedReexport->tracks.first()->segments.first()->points.at(i)->timestamp,
                 uncoveredSegment->points.at(i)->timestamp);
    }
}

template<typename Controls, typename Segment>
void verifyApproximationIndices(const Controls &controls, const Segment &segment, const char *context)
{
    int previousIndex = -1;
    for (const auto &control : controls) {
        const int index = control->getValues().value(QStringLiteral("trkpt_idx")).toInt();
        QVERIFY2(index >= previousIndex && index < segment->points.size(), context);
        previousIndex = index;
    }
    const auto finalIndex = segment->points.size() - 1;
    if (previousIndex != finalIndex)
        qInfo("%s", context);
    QCOMPARE(previousIndex, finalIndex);
    for (const auto &part : segment->routeSegments) {
        QVERIFY2(part->startTrackPointIndex.toInt() >= 0, context);
        QVERIFY2(part->startTrackPointIndex.toInt() + part->length.toInt() <= segment->points.size(), context);
    }
}

struct PartialRecording
{
    Document recorded = std::make_shared<OsmAnd::GpxDocument>();
    std::shared_ptr<OsmAnd::GpxDocument::Track> recordedTrack = std::make_shared<OsmAnd::GpxDocument::Track>();
    const QDateTime recordedTime = QDateTime::fromString(QStringLiteral("2026-01-01T12:00:00Z"), Qt::ISODate);
    Segment recordedSegment;
    Segment uncoveredSegment;
    QVariantList appliedPaths;

    void matchCoveredSegment(const QList<QPointF> &observed, const RouteProvider::Route &matched, const QUrl &fixture)
    {
        recordedSegment = makeSegment(observed, recordedTime);
        recordedTrack->segments.append(recordedSegment);
        recorded->tracks.append(recordedTrack);

        // A segment outside the offline map must not prevent applying the
        // matching segment or lose its original coordinates and timestamps.
        uncoveredSegment = std::make_shared<OsmAnd::GpxDocument::TrkSegment>();
        for (const QPointF coordinate : {QPointF(0.0, 0.0), QPointF(0.01, 0.01)}) {
            auto point = std::make_shared<OsmAnd::GpxDocument::WptPt>();
            point->position = {coordinate.y(), coordinate.x()};
            point->timestamp = recordedSegment->points.first()->timestamp;
            uncoveredSegment->points.append(point);
        }
        recordedTrack->segments.prepend(uncoveredSegment);
        MeasureRoute partial;
        partial.setRoutingMaps({fixture});
        QVERIFY(partial.load(*recorded));
        const auto originalMixedPaths = partial.paths();
        QVERIFY(partial.previewApproximation(QStringLiteral("car"), 100));
        QTRY_VERIFY_WITH_TIMEOUT(!partial.approximating(), 30000);
        QVERIFY2(partial.approximationPreview(), qPrintable(partial.approximationError()));
        QCOMPARE(partial.paths().first(), originalMixedPaths.first());
        QVERIFY(partial.paths().last().toList().size() > observed.size());
        const double uncoveredDistance = QGeoCoordinate(0, 0).distanceTo(QGeoCoordinate(0.01, 0.01));
        QVERIFY(qAbs(partial.distanceMeters() - matched.distance - uncoveredDistance) < 0.01);
        QVERIFY(partial.applyApproximation());
        const auto partialGpx = partial.toGpx();
        QVERIFY(partialGpx);
        const auto partialSegments = partialGpx->tracks.first()->segments;
        QCOMPARE(partialSegments.size(), 2);
        QVERIFY(partialSegments.first()->routeSegments.isEmpty());
        QCOMPARE(partialSegments.first()->points.size(), 2);
        QCOMPARE(partialSegments.first()->points.last()->timestamp, uncoveredSegment->points.last()->timestamp);
        QVERIFY(!partialSegments.last()->routeSegments.isEmpty());
        QCOMPARE(partialSegments.last()->points.first()->timestamp, recordedSegment->points.first()->timestamp);
        checksMatchedTimestamps(partialSegments);
        if (QTest::currentTestFailed())
            return;
        QCOMPARE(partialGpx->routes.size(), 2);
        QVERIFY(partialGpx->routes.first()->points.isEmpty());
        QCOMPARE(partialGpx->routes.last()->points.size(), observed.size());
        appliedPaths = partial.paths();
        QVERIFY(partial.undo());
        QCOMPARE(partial.paths(), originalMixedPaths);
        QVERIFY(partial.redo());
        QCOMPARE(partial.paths(), appliedPaths);
        const auto redoneGpx = partial.toGpx();
        QVERIFY(redoneGpx);
        QCOMPARE(redoneGpx->tracks.first()->segments.last()->points.first()->timestamp,
                 recordedSegment->points.first()->timestamp);

        retainsGeometryAfterPlainSegmentEdit(partialGpx, partialSegments);
        if (QTest::currentTestFailed())
            return;

        leavesMissingStartTimeUnset(recorded, recordedSegment, recordedTime, fixture);
        if (QTest::currentTestFailed())
            return;

        EmbeddedRouteChecks::rejectsUncoveredSegment(recorded, originalMixedPaths, fixture);
        if (QTest::currentTestFailed())
            return;
    }
};

struct MixedRouteEdits
{
    qsizetype embeddedParts = 0;
    qsizetype embeddedTypes = 0;
    std::shared_ptr<const OsmAnd::GpxDocument> mixedReloaded;

    void preserveUncoveredRoute(Tracks &savedTracks, const Document &approximated,
                                const Segment &recordedSegment, const QUrl &fixture)
    {
        // Relocate an embedded route outside the fixture while keeping its route
        // metadata and distinct profile. A second segment remains matchable.
        const auto relocated = std::const_pointer_cast<OsmAnd::GpxDocument>(savedTracks.document(0));
        auto embedded = relocated->tracks.first()->segments.first();
        auto embeddedControls = relocated->routes.first();
        for (auto &point : embedded->points) {
            point->position.latitude -= 56.9;
            point->position.longitude -= 24.1;
        }
        for (auto &point : embeddedControls->points) {
            point->position.latitude -= 56.9;
            point->position.longitude -= 24.1;
            point->removeExtension(QStringLiteral("profile"));
            auto profile = std::make_shared<OsmAnd::GpxExtensions::GpxExtension>();
            profile->name = QStringLiteral("profile");
            profile->value = QStringLiteral("bicycle");
            point->addExtension(profile);
        }
        relocated->tracks.first()->segments.append(recordedSegment);
        relocated->routes.append(std::make_shared<OsmAnd::GpxDocument::Route>());
        ignoresEmptySegmentWhenEditing(relocated, embedded, embeddedControls, fixture);
        if (QTest::currentTestFailed())
            return;
        MeasureRoute mixedSaved;
        mixedSaved.setRoutingMaps({fixture});
        QVERIFY(mixedSaved.load(*relocated));
        const auto embeddedPath = mixedSaved.paths().first();
        embeddedParts = embedded->routeSegments.size();
        embeddedTypes = embedded->routeTypes.size();
        const auto secondSegmentFirst = embeddedControls->points.size();
        QVERIFY(mixedSaved.points().size() > secondSegmentFirst + 1);
        QVERIFY(mixedSaved.reorderPoint(secondSegmentFirst, secondSegmentFirst + 1));
        QCOMPARE(mixedSaved.paths().first(), embeddedPath);
        QVERIFY(mixedSaved.undo());
        QCOMPARE(mixedSaved.paths().first(), embeddedPath);
        const auto mixedBeforeFailure = mixedSaved.paths();
        const bool mixedExportableBeforeFailure = bool(mixedSaved.toGpx());
        const auto committedError = mixedSaved.routingError();
        QVERIFY(mixedSaved.recalculateAll());
        QVERIFY(!mixedSaved.toGpx());
        QTRY_VERIFY_WITH_TIMEOUT(!mixedSaved.calculating(), 30000);
        QVERIFY(!mixedSaved.recalculationError().isEmpty());
        QCOMPARE(mixedSaved.routingError(), committedError);
        QCOMPARE(mixedSaved.paths(), mixedBeforeFailure);
        QCOMPARE(bool(mixedSaved.toGpx()), mixedExportableBeforeFailure);
        rollsBackAfterLaterLegFails(approximated, embedded, embeddedControls, fixture);
        if (QTest::currentTestFailed())
            return;
        QVERIFY(mixedSaved.previewApproximation(QStringLiteral("car"), 100));
        QTRY_VERIFY_WITH_TIMEOUT(!mixedSaved.approximating(), 30000);
        QVERIFY2(mixedSaved.approximationPreview(), qPrintable(mixedSaved.approximationError()));
        QCOMPARE(mixedSaved.paths().first(), embeddedPath);
        QVERIFY(mixedSaved.applyApproximation());
        const auto mixedAppliedPaths = mixedSaved.paths();
        // Editing an earlier segment must retain the independently matched tail.
        const auto matchedTail = mixedAppliedPaths.last();
        const auto boundary = embeddedControls->points.size() - 1;
        const auto boundaryPoint = mixedSaved.points().at(boundary).toPointF();
        QVERIFY(mixedSaved.addAfter(boundary, boundaryPoint + QPointF(.00001, 0)));
        QTRY_VERIFY_WITH_TIMEOUT(!mixedSaved.calculating(), 30000);
        QCOMPARE(mixedSaved.paths().last(), matchedTail);
        QVERIFY(mixedSaved.undo());
        QCOMPARE(mixedSaved.paths(), mixedAppliedPaths);
        QVERIFY(mixedSaved.redo());
        QCOMPARE(mixedSaved.paths().last(), matchedTail);
        QVERIFY(mixedSaved.undo());
        QCOMPARE(mixedSaved.paths(), mixedAppliedPaths);
        auto mixedExport = mixedSaved.toGpx();
        QVERIFY(mixedExport);
        QCOMPARE(mixedExport->tracks.first()->segments.first()->routeSegments.size(), embeddedParts);
        QCOMPARE(mixedExport->tracks.first()->segments.first()->routeTypes.size(), embeddedTypes);
        QCOMPARE(mixedExport->routes.first()->points.first()->getValues().value(QStringLiteral("profile")).toString(),
                 QStringLiteral("bicycle"));
        QCOMPARE(mixedExport->routes.last()->points.first()->getValues().value(QStringLiteral("profile")).toString(),
                 QStringLiteral("car"));
        retainsMatchedTailWithoutMaps(mixedSaved, mixedAppliedPaths, mixedExport, embeddedPath);
        if (QTest::currentTestFailed())
            return;
        const QTemporaryDir mixedDirectory;
        QVERIFY(mixedDirectory.isValid());
        Tracks mixedTracks(mixedDirectory.path());
        QVERIFY2(mixedTracks.saveRoute(*mixedExport, QStringLiteral("Mixed partial"), true), qPrintable(mixedTracks.error()));
        mixedReloaded = mixedTracks.document(0);
        QVERIFY(mixedReloaded);
        EmbeddedRouteChecks::invalidatesReorderedGeometryWithoutMaps(mixedReloaded, embeddedPath, boundary, embeddedParts, embeddedTypes);
        if (QTest::currentTestFailed())
            return;
    }
};

struct MeasurementEditor
{
    QQuickWindow *window;
    MeasureRoute *measurement;

    bool tap(QPointingDevice *touch, QQuickItem *target) const
    {
        return target && target->isEnabled() && CheckedTouch::tapControl(window, touch, target);
    }

    QQuickItem *item(const char *name) const
    {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    }

    void previewCompleteMatch(const QList<QPointF> &observed, QVariantList &originalPoints,
                              QVariantList &originalPaths, QPointingDevice *&touch)
    {
        measurement->reset();
        for (const auto &point : observed)
            QVERIFY(measurement->append(point));
        QVERIFY(!measurement->pointRoutingRestricted());
        measurement->setSelectedIndex(1);
        originalPoints = measurement->points();
        QVERIFY(measurement->previewApproximation(QStringLiteral("car"), -1));
        QTRY_VERIFY_WITH_TIMEOUT(!measurement->approximating(), 30000);
        QVERIFY(!measurement->approximationError().isEmpty());
        QCOMPARE(measurement->points(), originalPoints);
        QVERIFY(!measurement->approximationPreview());

        touch = QTest::createTouchDevice();
        QTRY_VERIFY(item("measurementRouting") && item("measurementRouting")->isVisible());
        QVERIFY(layersReady(window));
        originalPaths = measurement->paths();
        replacePreviewBeforeApplying(touch, originalPoints, originalPaths);
    }

    void openFromDrawer(QObject *action)
    {
        auto *entryTouch = QTest::createTouchDevice();
        auto *menu = sceneItem(window->contentItem(), QStringLiteral("compactMapMenu"));
        QTRY_VERIFY(menu && menu->isVisible());
        QVERIFY(tap(entryTouch, menu));
        auto *drawer = window->findChild<QObject *>(QStringLiteral("mainDrawer"));
        QVERIFY(drawer);
        QTRY_VERIFY(drawer->property("opened").toBool());
        const auto entry = [drawer, action] {
            return drawerActionItem(drawer->property("contentItem").value<QQuickItem *>(), action);
        };
        QTRY_VERIFY(entry());
        revealControl(entry());
        QTRY_VERIFY(entry() && QRect(QPoint(), window->size()).contains(sceneCenter(entry())));
        QVERIFY(tap(entryTouch, entry()));
        QTRY_VERIFY(!drawer->property("opened").toBool());
        QTRY_VERIFY(!drawer->property("visible").toBool());
        QTRY_VERIFY(window->property("measuring").toBool());
        QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("measureRoutePanel"))
                    && sceneItem(window->contentItem(), QStringLiteral("measureRoutePanel"))->isVisible());
    }

    void cancelAndUndoSnapWarning(const Document &recorded, QQuickItem *mixedDistance)
    {
        QVERIFY(measurement->load(*recorded));
        QVERIFY(measurement->approximationWarningNeeded());
        const auto recordedPoints = measurement->points();
        const auto recordedPaths = measurement->paths();
        auto *warningTouch = QTest::createTouchDevice();
        QTRY_VERIFY(item("measurementRouting") && item("measurementRouting")->isVisible());
        QVERIFY(layersReady(window));
        QVERIFY(tap(warningTouch, item("measurementRouting")));
        auto *warning = window->findChild<QObject *>(QStringLiteral("measurementSnapWarning"));
        QVERIFY(warning);
        QTRY_VERIFY(warning->property("opened").toBool());
        saveScreenshot(window, QStringLiteral("phone-measurement-snap-warning.png"));
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!warning->property("opened").toBool());
        QCOMPARE(measurement->points(), recordedPoints);
        QCOMPARE(measurement->paths(), recordedPaths);
        QVERIFY(tap(warningTouch, item("measurementRouting")));
        QTRY_VERIFY(warning->property("opened").toBool());
        QVERIFY(tap(warningTouch, item("measurementConnectStraight")));
        QTRY_VERIFY(!warning->property("opened").toBool());
        QVERIFY(!measurement->approximationWarningNeeded());
        QVERIFY(!measurement->pointRoutingRestricted());
        QCOMPARE(measurement->paths(), recordedPaths);
        QVERIFY(measurement->undo());
        QVERIFY(measurement->approximationWarningNeeded());
        QCOMPARE(measurement->points(), recordedPoints);
        QCOMPARE(measurement->paths(), recordedPaths);
        QVERIFY(measurement->redo());
        QVERIFY(!measurement->approximationWarningNeeded());
        QCOMPARE(measurement->points(), recordedPoints);
        QCOMPARE(measurement->paths(), recordedPaths);
        QVERIFY(measurement->undo());
        for (int handoff = 0; handoff < 2; ++handoff) {
            QVERIFY(tap(warningTouch, item("measurementRouting")));
            QTRY_VERIFY(warning->property("opened").toBool());
            QVERIFY(tap(warningTouch, item("measurementAttachRoads")));
            auto *warningApproximation = window->findChild<QObject *>(QStringLiteral("measurementApproximationDialog"));
            QVERIFY(warningApproximation);
            QTRY_VERIFY(warningApproximation->property("opened").toBool());
            QTRY_VERIFY(!warning->property("visible").toBool());
            auto *approximationProfile = item("approximationProfile");
            QVERIFY(approximationProfile);
            QCOMPARE(approximationProfile->property("currentValue").toString(), QStringLiteral("car"));
            QCOMPARE(mixedDistance->property("value").toInt(), 50);
            if (handoff == 0) {
                const auto warningSlider = mixedDistance->mapToScene(
                    QPointF(mixedDistance->width() * 0.95, mixedDistance->height() / 2)).toPoint();
                QTest::touchEvent(window, warningTouch).press(0, warningSlider, window);
                QTest::touchEvent(window, warningTouch).release(0, warningSlider, window);
                QTRY_VERIFY(mixedDistance->property("value").toDouble() > 50);
            }
            QVERIFY(tap(warningTouch, item("cancelApproximation")));
            QTRY_VERIFY(!warningApproximation->property("visible").toBool());
            QTRY_VERIFY_WITH_TIMEOUT(!measurement->approximating(), 30000);
            QVERIFY(!measurement->approximationPreview());
            QCOMPARE(measurement->points(), recordedPoints);
            QCOMPARE(measurement->paths(), recordedPaths);
            QVERIFY(measurement->approximationWarningNeeded());
        }
    }

    void adjustThresholdFromKeyboard(QQuickItem *approximationProfile, QQuickItem *distance)
    {
        // Start from the adjacent profile control and reach the slider with Tab.
        approximationProfile->forceActiveFocus(Qt::TabFocusReason);
        QTRY_VERIFY(approximationProfile->hasActiveFocus());
        for (int i = 0; i < 10 && !distance->hasActiveFocus(); ++i)
            QTest::keyClick(window, Qt::Key_Tab);
        QVERIFY(distance->hasActiveFocus());
        const int initialDistance = distance->property("value").toInt();
        QVERIFY(initialDistance >= 10 && initialDistance <= 100);
        QTest::keyClick(window, Qt::Key_Left);
        QCOMPARE(distance->property("value").toInt(), initialDistance - 5);
        QTest::keyClick(window, Qt::Key_Left);
        QCOMPARE(distance->property("value").toInt(), initialDistance - 10);
        QTest::keyClick(window, Qt::Key_Right);
        QCOMPARE(distance->property("value").toInt(), initialDistance - 5);
        // Android Material Slider also accepts plus, equals and minus.
        QTest::keyClick(window, Qt::Key_Plus);
        QCOMPARE(distance->property("value").toInt(), initialDistance);
        QTest::keyClick(window, Qt::Key_Minus);
        QCOMPARE(distance->property("value").toInt(), initialDistance - 5);
        QTest::keyClick(window, Qt::Key_Equal);
        QCOMPARE(distance->property("value").toInt(), initialDistance);
        QVERIFY(distance->hasActiveFocus());
    }

    void replacePreviewBeforeApplying(
        QPointingDevice *touch,
        const QVariantList &originalPoints,
        const QVariantList &originalPaths)
    {
        QVERIFY(measurement->setRoutingProfile(QStringLiteral("bicycle"), MeasureRoute::NewPoints));
        QVERIFY(tap(touch, item("approximateMeasurement")));
        auto *approximation = window->findChild<QObject *>(QStringLiteral("measurementApproximationDialog"));
        QVERIFY(approximation);
        QTRY_VERIFY(approximation->property("opened").toBool());
        auto *approximationProfile = item("approximationProfile");
        QVERIFY(approximationProfile);
        QCOMPARE(approximationProfile->property("currentValue").toString(), QStringLiteral("bicycle"));
        auto *distance = item("approximationDistance");
        QVERIFY(distance);
        auto *accessibleDistance = QAccessible::queryAccessibleInterface(distance);
        QVERIFY(accessibleDistance);
        QCOMPARE(accessibleDistance->role(), QAccessible::Slider);
        QCOMPARE(accessibleDistance->text(QAccessible::Name), QStringLiteral("Threshold distance (m)"));
        // Each new approximation starts with Android's default threshold.
        QCOMPARE(distance->property("value").toInt(), 50);
        QVERIFY(measurement->approximating());
        QVERIFY(item("approximationProgress")->isVisible());
        adjustThresholdFromKeyboard(approximationProfile, distance);
        if (QTest::currentTestFailed())
            return;
        QVERIFY(tap(touch, item("cancelApproximation")));
        QTRY_VERIFY_WITH_TIMEOUT(!measurement->approximating(), 30000);
        QVERIFY(!measurement->approximationPreview());
        QCOMPARE(measurement->paths(), originalPaths);
        QCOMPARE(measurement->routingProfile(), QStringLiteral("bicycle"));
        QVERIFY(measurement->undo());
        QVERIFY(tap(touch, item("approximateMeasurement")));
        QTRY_VERIFY(approximation->property("opened").toBool());
        // This sparse Riga fixture needs a wider matching threshold than the
        // default; change it by touch while the initial calculation is running.
        const auto sliderRight = distance->mapToScene(QPointF(distance->width() * 0.95, distance->height() / 2)).toPoint();
        QTest::touchEvent(window, touch).press(0, sliderRight, window);
        QTest::touchEvent(window, touch).release(0, sliderRight, window);
        QTRY_VERIFY(distance->property("value").toDouble() > 50);
        QCOMPARE(accessibleDistance->text(QAccessible::Name), QStringLiteral("Threshold distance (m)"));
        QTRY_VERIFY_WITH_TIMEOUT(!measurement->approximating(), 30000);
        QVERIFY2(measurement->approximationError().isEmpty(), qPrintable(measurement->approximationError()));
        QVERIFY(measurement->approximationPreview());
        saveScreenshot(window, QStringLiteral("phone-measurement-approximation.png"));
        // A user-selected threshold automatically replaces the preview, without
        // committing the original control points.
        const auto sliderEnd = distance->mapToScene(QPointF(distance->width(), distance->height() / 2)).toPoint();
        QTest::touchEvent(window, touch).press(0, sliderEnd, window);
        QTest::touchEvent(window, touch).release(0, sliderEnd, window);
        QTRY_VERIFY_WITH_TIMEOUT(!measurement->approximating(), 30000);
        QVERIFY2(measurement->approximationPreview(), qPrintable(measurement->approximationError()));
        QCOMPARE(measurement->points(), originalPoints);
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!approximation->property("opened").toBool());
        QTRY_VERIFY_WITH_TIMEOUT(!measurement->approximating(), 30000);
        QVERIFY(!measurement->approximationPreview());
        QCOMPARE(measurement->paths(), originalPaths);
        QVERIFY(tap(touch, item("approximateMeasurement")));
        QTRY_VERIFY(approximation->property("opened").toBool());
        QCOMPARE(distance->property("value").toInt(), 50);
        const auto reopenedSliderRight = distance->mapToScene(
            QPointF(distance->width() * 0.95, distance->height() / 2)).toPoint();
        QTest::touchEvent(window, touch).press(0, reopenedSliderRight, window);
        QTest::touchEvent(window, touch).release(0, reopenedSliderRight, window);
        QTRY_VERIFY(distance->property("value").toDouble() > 50);
        QTRY_VERIFY_WITH_TIMEOUT(!measurement->approximating(), 30000);
        QVERIFY2(measurement->approximationPreview(), qPrintable(measurement->approximationError()));
        QVERIFY(tap(touch, item("applyApproximation")));
        QTRY_VERIFY(!approximation->property("opened").toBool());
    }

    void cancelRetryAndRecalculate(
        QPointingDevice *touch,
        const QVariantList &originalPoints,
        const QVariantList &originalPaths)
    {
        // Cancellation never changes the control points and retry starts a fresh calculation.
        QVERIFY(measurement->setRoutingProfile(QStringLiteral("car"), MeasureRoute::EntireRoute));
        QVERIFY(measurement->calculating());
        measurement->cancelRouting();
        QVERIFY(!measurement->calculating());
        QVERIFY(!measurement->routingError().isEmpty());
        QCOMPARE(measurement->points(), originalPoints);
        QVERIFY(!measurement->toGpx());
        measurement->retryRouting();
        QTRY_VERIFY_WITH_TIMEOUT(!measurement->calculating(), 30000);
        QVERIFY2(measurement->routingError().isEmpty(), qPrintable(measurement->routingError()));
        QVERIFY(measurement->undo());
        QCOMPARE(measurement->paths(), originalPaths);
        QVERIFY(tap(touch, item("measurementRouting")));
        auto *dialog = window->findChild<QObject *>(QStringLiteral("measurementRoutingDialog"));
        QVERIFY(dialog);
        QTRY_VERIFY(dialog->property("opened").toBool());
        QTRY_VERIFY(item("measurementRouteProfile") && item("measurementRouteScope") && item("applyMeasurementRouting"));
        QVERIFY(item("measurementRouteProfile")->setProperty("currentIndex", 1));
        QVERIFY(item("measurementRouteScope")->setProperty("currentIndex", 2));
        QVERIFY(layersReady(window));
        QVERIFY(tap(touch, item("applyMeasurementRouting")));
        QTRY_VERIFY(!dialog->property("opened").toBool());
        QTRY_VERIFY_WITH_TIMEOUT(!measurement->calculating(), 8000);
        QVERIFY2(measurement->routingError().isEmpty(), qPrintable(measurement->routingError()));
        QCOMPARE(measurement->points().size(), 3);
        const auto routedPaths = measurement->paths();
        QCOMPARE(routedPaths.size(), 1);
        QVERIFY(routedPaths.constFirst().toList().size() > 5);
        const auto beforeRecalculate = measurement->points();
        QVERIFY(tap(touch, item("measurementRouting")));
        QTRY_VERIFY(dialog->property("opened").toBool());
        QTRY_VERIFY(item("recalculateMeasurementRoute") && item("recalculateMeasurementRoute")->isVisible());
        QVERIFY(layersReady(window));
        saveScreenshot(window, QStringLiteral("phone-measurement-recalculate-action.png"));
        QVERIFY(tap(touch, item("recalculateMeasurementRoute")));
        QTRY_VERIFY(!dialog->property("opened").toBool());
        QTRY_VERIFY_WITH_TIMEOUT(!measurement->calculating(), 30000);
        QVERIFY2(measurement->recalculationError().isEmpty(), qPrintable(measurement->recalculationError()));
        QVERIFY2(measurement->routingError().isEmpty(), qPrintable(measurement->routingError()));
        QCOMPARE(measurement->points(), beforeRecalculate);
        QTRY_VERIFY(showsTrack(window->grabWindow(), qRgb(220, 101, 50)));
        saveScreenshot(window, QStringLiteral("phone-snapped-measurement.png"));
    }

    void clearAndRestoreEmbeddedRoute(
        const std::shared_ptr<const OsmAnd::GpxDocument> &mixedReloaded,
        QPointingDevice *mixedTouch,
        qsizetype embeddedParts,
        qsizetype embeddedTypes)
    {
        // Clear and restore an embedded routed segment through the editor controls.
        QVERIFY(measurement->load(*mixedReloaded));
        const auto beforeClearPoints = measurement->points();
        const auto beforeClearPaths = measurement->paths();
        QTRY_VERIFY(item("measurementEditPoints") && item("measurementEditPoints")->isEnabled());
        QVERIFY(tap(mixedTouch, item("measurementEditPoints")));
        auto *clearOptions = window->findChild<QObject *>(QStringLiteral("measurementOptions"));
        QVERIFY(clearOptions);
        QTRY_VERIFY(clearOptions->property("opened").toBool());
        QTRY_VERIFY(item("clearMeasurement") && item("clearMeasurement")->isVisible());
        saveScreenshot(window, QStringLiteral("phone-measurement-clear-options.png"));
        QVERIFY(tap(mixedTouch, item("clearMeasurement")));
        QTRY_VERIFY(!clearOptions->property("opened").toBool());
        QTRY_VERIFY(measurement->points().isEmpty());
        QTRY_VERIFY(item("undoMeasureRoute") && item("undoMeasureRoute")->isEnabled());
        QVERIFY(tap(mixedTouch, item("undoMeasureRoute")));
        QTRY_COMPARE(measurement->points(), beforeClearPoints);
        QCOMPARE(measurement->paths(), beforeClearPaths);
        const auto clearRestored = measurement->toGpx();
        QVERIFY(clearRestored);
        QCOMPARE(clearRestored->tracks.first()->segments.first()->routeSegments.size(), embeddedParts);
        QCOMPARE(clearRestored->tracks.first()->segments.first()->routeTypes.size(), embeddedTypes);
        QCOMPARE(clearRestored->routes.first()->points.first()->getValues().value(QStringLiteral("profile")).toString(),
                 QStringLiteral("bicycle"));
        QTRY_VERIFY(item("redoMeasureRoute") && item("redoMeasureRoute")->isEnabled());
        QVERIFY(tap(mixedTouch, item("redoMeasureRoute")));
        QTRY_VERIFY(measurement->points().isEmpty());
    }

    void recoverAndNavigate(MapView *map)
    {
        QVERIFY(map->loadMeasurement(0, -1, -1, measurement));
        QTRY_VERIFY_WITH_TIMEOUT(!measurement->calculating(), 8000);
        QCOMPARE(measurement->points().size(), 3);
        QVERIFY(!measurement->canUndo());
        QVERIFY(measurement->movePoint(1, {24.15, 56.96}));
        QTRY_VERIFY_WITH_TIMEOUT(!measurement->calculating(), 8000);
        QVERIFY(!measurement->routingError().isEmpty());
        QVERIFY(!item("saveMeasurement")->isEnabled());
        QVERIFY(!map->navigateMeasurement(measurement));
        QVERIFY(measurement->undo());
        QTRY_VERIFY_WITH_TIMEOUT(!measurement->calculating(), 8000);
        QVERIFY2(measurement->routingError().isEmpty(), qPrintable(measurement->routingError()));
        QVERIFY(map->navigateMeasurement(measurement));
        QVERIFY(map->routePlanner()->followingTrack());
        QTRY_COMPARE(map->routePlanner()->state(), RoutePlanner::Ready);
    }

    void verifyMixedExport(const PartialRecording &sample, qsizetype observedCount)
    {
        const auto &uncoveredSegment = sample.uncoveredSegment;
        const auto mixedApplied = measurement->toGpx();
        QVERIFY(mixedApplied);
        QCOMPARE(mixedApplied->tracks.first()->segments.size(), 2);
        const auto untouched = mixedApplied->tracks.first()->segments.first();
        const auto routed = mixedApplied->tracks.first()->segments.last();
        QCOMPARE(untouched->points.size(), uncoveredSegment->points.size());
        for (qsizetype i = 0; i < untouched->points.size(); ++i) {
            QCOMPARE(untouched->points.at(i)->position.latitude, uncoveredSegment->points.at(i)->position.latitude);
            QCOMPARE(untouched->points.at(i)->position.longitude, uncoveredSegment->points.at(i)->position.longitude);
            QCOMPARE(untouched->points.at(i)->timestamp, uncoveredSegment->points.at(i)->timestamp);
        }
        QVERIFY(untouched->routeSegments.isEmpty());
        QVERIFY(!routed->routeSegments.isEmpty());
        QCOMPARE(mixedApplied->routes.size(), 2);
        const auto routedControls = mixedApplied->routes.last()->points;
        QCOMPARE(routedControls.size(), observedCount);
        verifyApproximationIndices(routedControls, routed, "Routed tail of mixed approximation");
        if (QTest::currentTestFailed()) return;
        roundTripsPlainAndRoutedSegments(mixedApplied, uncoveredSegment);
        if (QTest::currentTestFailed())
            return;
    }

    void applyAndUndoPartialMatch(PartialRecording &sample, const QUrl &fixture, qsizetype observedCount,
                                  QPointingDevice *&mixedTouch)
    {
        const auto &recorded = sample.recorded;
        const auto &appliedPaths = sample.appliedPaths;
        // Exercise the same partial result through the editor's visible controls.
        QVERIFY(measurement->load(*recorded));
        const auto mixedBeforeTouch = measurement->paths();
        mixedTouch = QTest::createTouchDevice();
        QTRY_VERIFY(item("approximateMeasurement") && item("approximateMeasurement")->isVisible());
        QVERIFY(layersReady(window));
        const auto approximate = [this] { return item("approximateMeasurement"); };
        QTRY_VERIFY(approximate() && approximate()->isEnabled());
        QTRY_VERIFY(approximate() && QRect(QPoint(), window->size()).contains(sceneCenter(approximate())));
        saveScreenshot(window, QStringLiteral("phone-measurement-partial-before-approximate.png"));
        QVERIFY(tap(mixedTouch, approximate()));
        auto *mixedDialog = window->findChild<QObject *>(QStringLiteral("measurementApproximationDialog"));
        QVERIFY(mixedDialog);
        QTRY_VERIFY(mixedDialog->property("opened").toBool());
        auto *mixedDistance = item("approximationDistance");
        QVERIFY(mixedDistance && mixedDistance->isVisible() && mixedDistance->isEnabled());
        // Compare the keyboard-selected preview against the same recorded fixture
        // approximated directly, and require a distinguishable zero-threshold oracle.
        MeasureRoute zeroThreshold;
        zeroThreshold.setRoutingMaps({fixture});
        QVERIFY(zeroThreshold.load(*recorded));
        QVERIFY(zeroThreshold.previewApproximation(QStringLiteral("car"), 0));
        QTRY_VERIFY_WITH_TIMEOUT(!zeroThreshold.approximating(), 30000);
        QVERIFY(!zeroThreshold.approximationPreview() || zeroThreshold.paths() != appliedPaths);
        mixedDistance->forceActiveFocus(Qt::TabFocusReason);
        QTRY_VERIFY(mixedDistance->hasActiveFocus());
        for (int i = 0; i < 20; ++i)
            QTest::keyClick(window, Qt::Key_Right);
        QCOMPARE(mixedDistance->property("value").toInt(), 100);
        QTRY_VERIFY_WITH_TIMEOUT(!measurement->approximating(), 30000);
        QVERIFY2(measurement->approximationPreview(), qPrintable(measurement->approximationError()));
        QCOMPARE(measurement->paths(), appliedPaths);
        QTRY_VERIFY(mixedDistance->width() > 0 && mixedDistance->height() > 0);
        const auto endSlider = mixedDistance->mapToScene(QPointF(mixedDistance->width() * 0.95, mixedDistance->height() / 2)).toPoint();
        QVERIFY(QRect(QPoint(), window->size()).contains(endSlider));
        QTest::touchEvent(window, mixedTouch).press(0, endSlider, window);
        QTest::touchEvent(window, mixedTouch).release(0, endSlider, window);
        QTRY_VERIFY(mixedDistance->property("value").toDouble() > 50);
        QTRY_VERIFY_WITH_TIMEOUT(!measurement->approximating(), 30000);
        QVERIFY2(measurement->approximationPreview(), qPrintable(measurement->approximationError()));
        QCOMPARE(measurement->paths().first(), mixedBeforeTouch.first());
        QVERIFY(measurement->paths().last() != mixedBeforeTouch.last());
        auto *mixedStatus = item("approximationStatus");
        QVERIFY(mixedStatus);
        QVERIFY(mixedStatus->property("text").toString().isEmpty());
        QVERIFY(item("applyApproximation")->isEnabled());
        saveScreenshot(window, QStringLiteral("phone-measurement-partial-preview.png"));
        QVERIFY(tap(mixedTouch, item("applyApproximation")));
        QTRY_VERIFY(!mixedDialog->property("opened").toBool());
        QVERIFY(!measurement->approximationPreview());
        QCOMPARE(measurement->paths().first(), mixedBeforeTouch.first());
        QVERIFY(measurement->paths().last() != mixedBeforeTouch.last());
        verifyMixedExport(sample, observedCount);
        if (QTest::currentTestFailed())
            return;
        saveScreenshot(window, QStringLiteral("phone-measurement-partial-applied.png"));
        QTRY_VERIFY(item("undoMeasureRoute") && item("undoMeasureRoute")->isEnabled());
        QVERIFY(tap(mixedTouch, item("undoMeasureRoute")));
        QTRY_COMPARE(measurement->paths(), mixedBeforeTouch);
        const auto mixedUndone = measurement->toGpx();
        QVERIFY(mixedUndone);
        QCOMPARE(mixedUndone->tracks.first()->segments.size(), 2);
        QVERIFY(mixedUndone->tracks.first()->segments.first()->routeSegments.isEmpty());
        QVERIFY(mixedUndone->tracks.first()->segments.last()->routeSegments.isEmpty());
        sample.recordedTrack->segments.removeFirst();

        cancelAndUndoSnapWarning(recorded, mixedDistance);
        if (QTest::currentTestFailed())
            return;
        QCOMPARE(sample.recordedSegment->points.size(), 3);
    }
};
}

static void saveMatchedRoute(const Document &approximated, Tracks &savedTracks,
                             std::shared_ptr<const OsmAnd::GpxDocument> &savedApproximation)
{
    const auto matchedSegment = approximated->tracks.first()->segments.first();
    const auto matchedControls = approximated->routes.first()->points;
    QCOMPARE(matchedControls.size(), 3);
    verifyApproximationIndices(matchedControls, matchedSegment, "Single-segment approximation");
    if (QTest::currentTestFailed()) return;
    QVERIFY2(savedTracks.saveRoute(*approximated, QStringLiteral("Approximated copy"), true),
             qPrintable(savedTracks.error()));
    savedApproximation = savedTracks.document(0);
    QVERIFY(savedApproximation);
    QCOMPARE(savedApproximation->routes.first()->points.size(), 3);
    QVERIFY(!savedApproximation->tracks.first()->segments.first()->routeSegments.isEmpty());
}

void MapViewTest::snapsMeasuredRouteWithTouch()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    Tracks tracks(directory.path());
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                          {QStringLiteral("tracks"), QVariant::fromValue(&tracks)}});
    QVERIFY(window);
    if (qEnvironmentVariableIsSet("OSMLIN_PORTRAIT_TEST"))
        window->showMaximized();
    auto *map = window->findChild<MapView *>();
    auto *measurement = window->findChild<MeasureRoute *>();
    QVERIFY(map && measurement);
    const QPointF start(24.159547, 56.92607);
    const QPointF finish(24.169659, 56.923128);
    const auto fixture = QUrl::fromLocalFile(QStringLiteral(OSMLIN_TEST_MAP));
    const QList<QPointF> observed{start, {24.164, 56.925}, finish};
    const auto matched = RouteProvider::approximateTrack({fixture}, observed, QStringLiteral("car"), 100, {});
    QVERIFY2(matched.error.isEmpty(), qPrintable(matched.error));
    map->restoreMaps({fixture}, (start + finish) / 2, 15);
    QTRY_VERIFY(map->mapAvailable());
    auto *action = window->findChild<QObject *>(QStringLiteral("measureRouteAction"));
    QVERIFY(action);
    MeasurementEditor editor{window, measurement};
    editor.openFromDrawer(action);
    if (QTest::currentTestFailed())
        return;
    PartialRecording sample;
    sample.matchCoveredSegment(observed, matched, fixture);
    if (QTest::currentTestFailed())
        return;
    QPointingDevice *mixedTouch = nullptr;
    editor.applyAndUndoPartialMatch(sample, fixture, observed.size(), mixedTouch);
    if (QTest::currentTestFailed())
        return;

    QVariantList originalPoints, originalPaths;
    QPointingDevice *touch = nullptr;
    editor.previewCompleteMatch(observed, originalPoints, originalPaths, touch);
    if (QTest::currentTestFailed())
        return;
    const auto approximated = measurement->toGpx();
    QVERIFY(approximated);
    const QTemporaryDir savedDirectory;
    QVERIFY(savedDirectory.isValid());
    Tracks savedTracks(savedDirectory.path());
    std::shared_ptr<const OsmAnd::GpxDocument> savedApproximation;
    saveMatchedRoute(approximated, savedTracks, savedApproximation);
    if (QTest::currentTestFailed())
        return;
    MixedRouteEdits edits;
    edits.preserveUncoveredRoute(savedTracks, approximated, sample.recordedSegment, fixture);
    if (QTest::currentTestFailed())
        return;

    EmbeddedRouteChecks::roundTripsMatchedGeometry(savedApproximation, approximated, measurement, fixture);
    if (QTest::currentTestFailed())
        return;

    const auto followed = RouteProvider::followTrack({approximated}, {fixture}, QStringLiteral("car"), {});
    QVERIFY2(followed.error.isEmpty(), qPrintable(followed.error));
    QVERIFY(measurement->undo());
    QCOMPARE(measurement->paths(), originalPaths);
    editor.cancelRetryAndRecalculate(touch, originalPoints, originalPaths);
    if (QTest::currentTestFailed())
        return;

    QVERIFY2(map->saveMeasurement(measurement, QStringLiteral("Mixed route")).isEmpty(),
             qPrintable(tracks.error()));
    EmbeddedRouteChecks::comparesLiveAndSavedTurns(tracks, measurement, fixture);
    if (QTest::currentTestFailed())
        return;

    editor.clearAndRestoreEmbeddedRoute(edits.mixedReloaded, mixedTouch, edits.embeddedParts, edits.embeddedTypes);
    if (QTest::currentTestFailed())
        return;

    editor.recoverAndNavigate(map);
}
