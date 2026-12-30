#include <OsmAndCore/QtExtensions.h>

#include "MeasurementRouteChecks.h"
#include "routing/measurement/MeasureRoute.h"
#include "tracks/Tracks.h"
#include <QTemporaryDir>
#include <QTimeZone>
#include <QtMath>
#include <QtTest>
#include <algorithm>
#include <cmath>

namespace MeasurementRouteChecks {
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
}
