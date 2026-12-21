#pragma once

#include <QVariantMap>

class QString;
class TrackAnalysis;
namespace OsmAnd { class GpxDocument; }

// Read-only chart and interval queries. Library selection and persistence remain
// the responsibility of Tracks; segment choices refer to a particular file revision.
namespace TrackAnalysisService {
QVariantMap routeChart(const OsmAnd::GpxDocument *document);
QVariantMap segmentChart(const QString &path, const QVariantMap &choice);
QVariantMap segmentIntervals(const QString &path, const QVariantMap &choice,
                             const QString &type, double interval);
QVariantMap intervals(const TrackAnalysis &analysis, const QVariantMap &split);
}
