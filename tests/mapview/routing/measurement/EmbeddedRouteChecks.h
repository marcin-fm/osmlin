#pragma once

#include <memory>

class QUrl;
namespace OsmAnd { class GpxDocument; }

namespace EmbeddedRouteChecks
{
void preservesRouteOnInterruptedRecalculation(
    const std::shared_ptr<const OsmAnd::GpxDocument> &savedApproximation, const QUrl &fixture);
void rejectsPartialLoopRecalculation(
    const std::shared_ptr<const OsmAnd::GpxDocument> &approximated, const QUrl &fixture);
void recoversDamagedMetadata(
    const std::shared_ptr<const OsmAnd::GpxDocument> &secondDocument, const QUrl &fixture);
}
