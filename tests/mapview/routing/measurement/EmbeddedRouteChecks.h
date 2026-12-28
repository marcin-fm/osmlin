#pragma once

#include <memory>
#include <QVariant>

class MeasureRoute;
class Tracks;

class QUrl;
namespace OsmAnd { class GpxDocument; }

namespace EmbeddedRouteChecks
{
void ignoresEmptySegmentWhenEditing(
    const std::shared_ptr<OsmAnd::GpxDocument> &relocated,
    const QUrl &fixture);
void rejectsUncoveredSegment(
    const std::shared_ptr<const OsmAnd::GpxDocument> &recorded, const QVariantList &originalMixedPaths, const QUrl &fixture);
void preservesRouteOnInterruptedRecalculation(
    const std::shared_ptr<const OsmAnd::GpxDocument> &savedApproximation, const QUrl &fixture);
void rejectsPartialLoopRecalculation(
    const std::shared_ptr<const OsmAnd::GpxDocument> &approximated, const QUrl &fixture);
void recoversDamagedMetadata(
    const std::shared_ptr<const OsmAnd::GpxDocument> &secondDocument, const QUrl &fixture);
void alignsControlsAfterPlainSegment(
    const std::shared_ptr<const OsmAnd::GpxDocument> &savedApproximation,
    const QVariantList &reopenedPaths);
void retainsRouteWhenEditingAnotherSegment(
    const std::shared_ptr<const OsmAnd::GpxDocument> &savedApproximation);
void roundTripsMatchedGeometry(
    const std::shared_ptr<const OsmAnd::GpxDocument> &savedApproximation,
    const std::shared_ptr<const OsmAnd::GpxDocument> &approximated,
    MeasureRoute *measurement,
    const QUrl &fixture);
void invalidatesReorderedGeometryWithoutMaps(
    const std::shared_ptr<const OsmAnd::GpxDocument> &mixedReloaded,
    const QVariant &embeddedPath,
    qsizetype boundary,
    qsizetype embeddedParts,
    qsizetype embeddedTypes);
void comparesLiveAndSavedTurns(Tracks &tracks, MeasureRoute *measurement, const QUrl &fixture);
}
