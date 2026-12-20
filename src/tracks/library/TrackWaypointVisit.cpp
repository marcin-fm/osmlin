#include <OsmAndCore/QtExtensions.h>

#include "tracks/TrackWaypoints.h"

#include <OsmAndCore/GpxDocument.h>
#include <QDateTime>
#include <QDir>
#include <QSaveFile>
#include <QTimeZone>

#include <cmath>

TrackWaypoints::VisitUpdate TrackWaypoints::setVisitedAt(
    const QString &directory, const QString &path, int index, const QString &name,
    const QString &category, const QPointF &location, qint64 visitedAt)
{
    const auto gpx = path.isEmpty() ? nullptr : OsmAnd::GpxDocument::loadFrom(path);
    if (!gpx || index >= gpx->points.size())
        return {VisitResult::Missing, {}};
    auto &point = gpx->points[index];
    // The native GPX writer rounds coordinates to seven decimal places.
    constexpr double tolerance = 0.00000005 + 1e-12;
    if (point->name != name || point->type != category
        || std::abs(point->position.longitude - location.x()) > tolerance
        || std::abs(point->position.latitude - location.y()) > tolerance)
        return {VisitResult::Changed, {}};
    const auto visitedDate = QStringLiteral("visited_date");
    point->removeExtension(visitedDate);
    if (visitedAt) {
        auto extension = std::make_shared<OsmAnd::GpxExtensions::GpxExtension>();
        extension->name = visitedDate;
        extension->value = QDateTime::fromMSecsSinceEpoch(visitedAt, QTimeZone::UTC).toString(Qt::ISODateWithMs);
        point->addExtension(extension);
    }
    if (!QDir().mkpath(directory))
        return {VisitResult::DirectoryFailed, {}};
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly) || !gpx->saveTo(file, path, QStringLiteral("osmlin"))
        || !file.commit())
        return {VisitResult::SaveFailed, {}};
    return {VisitResult::Saved, gpx};
}
