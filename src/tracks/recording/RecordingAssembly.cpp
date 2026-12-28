#include <OsmAndCore/QtExtensions.h>

#include "RecordingAssembly.h"

#include <OsmAndCore/GpxDocument.h>
#include <QTimeZone>
#include <QUuid>
#include <algorithm>
#include <utility>

namespace {
template<typename DocumentFor>
QMap<QDate, QList<QPair<QString, QString>>> appendWaypoints(
    QList<RecordingAssembly::Waypoint> exportedWaypoints, const DocumentFor &documentFor)
{
    // SavingTrackHelper.collectDBPoints exports by date, independently of
    // the in-memory waypoint list shown to the user.
    std::stable_sort(exportedWaypoints.begin(), exportedWaypoints.end(),
                     [](const RecordingAssembly::Waypoint &a, const RecordingAssembly::Waypoint &b) {
                         return a.time < b.time;
                     });
    QMap<QDate, QList<QPair<QString, QString>>> rawLinks;
    for (const auto &saved : std::as_const(exportedWaypoints)) {
        auto point = std::make_shared<OsmAnd::GpxDocument::WptPt>();
        point->position = {saved.location.y(), saved.location.x()};
        point->timestamp = saved.time;
        point->name = saved.name;
        point->type = saved.category;
        point->description = saved.description;
        // SavingTrackHelper.collectDBPoints treats three-character extensions
        // as links for recorded media waypoints and JOSM interoperability.
        if (saved.name.size() > 4 && saved.name.at(saved.name.size() - 4) == u'.') {
            auto link = std::make_shared<OsmAnd::GpxDocument::Link>();
            const auto marker = QStringLiteral("osmlin-recorded-link-")
                + QUuid::createUuid().toString(QUuid::Id128);
            link->url = QUrl(marker);
            point->links.append(link);
            rawLinks[saved.time.toLocalTime().date()].append({marker, saved.name});
        }
        const auto addAppearance = [&point](const QString &name, const QString &value) {
            if (value.isEmpty())
                return;
            auto extension = std::make_shared<OsmAnd::GpxExtensions::GpxExtension>();
            extension->prefix = QStringLiteral("osmand");
            extension->name = name;
            extension->value = value;
            point->addExtension(extension);
        };
        addAppearance(QStringLiteral("color"), saved.color);
        addAppearance(QStringLiteral("icon"), saved.icon);
        addAppearance(QStringLiteral("background"), saved.background);
        addAppearance(QStringLiteral("address"), saved.address);
        documentFor(saved.time)->points.append(point);
    }
    return rawLinks;
}
}

RecordingAssembly::Result RecordingAssembly::assemble(
    const QList<RecordingSplitEvent> &events, const QList<const RecordingMetrics::RecordedFix *> &allFixes,
    const QList<Waypoint> &waypoints, bool autoSplit, const QString &trackName, const QString &activity)
{
    QMap<QDate, std::shared_ptr<OsmAnd::GpxDocument>> documents;
    const auto documentFor = [&](const QDateTime &time) {
        const auto date = time.toLocalTime().date();
        auto &document = documents[date];
        if (!document) {
            document = std::make_shared<OsmAnd::GpxDocument>();
            document->metadata = std::make_shared<OsmAnd::GpxDocument::Metadata>();
            document->metadata->name = trackName;
            document->metadata->timestamp = time;
            if (!activity.isEmpty()) {
                auto extension = std::make_shared<OsmAnd::GpxExtensions::GpxExtension>();
                extension->name = QStringLiteral("activity");
                extension->value = activity;
                document->metadata->addExtension(extension);
            }
        }
        return document;
    };
    const auto groups = splitRecordedEvents(events, autoSplit);
    for (const auto &group : groups) {
        auto track = std::make_shared<OsmAnd::GpxDocument::Track>();
        track->name = trackName;
        for (const auto &indices : group.segments) {
            if (indices.isEmpty())
                continue;
            auto segment = std::make_shared<OsmAnd::GpxDocument::TrkSegment>();
            for (const auto index : indices) {
                const auto &sample = *allFixes.at(index);
                const auto &fix = sample.position;
                auto point = std::make_shared<OsmAnd::GpxDocument::WptPt>();
                const auto coordinate = fix.coordinate();
                point->position = {coordinate.latitude(), coordinate.longitude()};
                point->elevation = coordinate.altitude();
                point->timestamp = fix.timestamp();
                point->horizontalDilutionOfPrecision = fix.attribute(QGeoPositionInfo::HorizontalAccuracy);
                point->speed = fix.attribute(QGeoPositionInfo::GroundSpeed);
                if (sample.heartRate || sample.cycling.cadence) {
                    auto extension = std::make_shared<OsmAnd::GpxExtensions::GpxExtension>();
                    extension->prefix = QStringLiteral("gpxtpx");
                    extension->name = QStringLiteral("TrackPointExtension");
                    const auto add = [&extension](const QString &name, const QString &value) {
                        auto child = std::make_shared<OsmAnd::GpxExtensions::GpxExtension>();
                        child->prefix = extension->prefix;
                        child->name = name;
                        child->value = value;
                        extension->subextensions.append(child);
                    };
                    if (sample.heartRate)
                        add(QStringLiteral("hr"), QString::number(*sample.heartRate));
                    if (sample.cycling.cadence)
                        add(QStringLiteral("cad"), QString::number(*sample.cycling.cadence, 'g', 15));
                    point->addExtension(extension);
                }
                const auto addSensor = [&point](const QString &name, const std::optional<double> &value) {
                    if (!value)
                        return;
                    auto extension = std::make_shared<OsmAnd::GpxExtensions::GpxExtension>();
                    extension->prefix = QStringLiteral("osmand");
                    extension->name = name;
                    extension->value = QString::number(*value, 'g', 15);
                    point->addExtension(extension);
                };
                addSensor(QStringLiteral("speed_sensor"), sample.cycling.speed);
                addSensor(QStringLiteral("bike_distance_sensor"), sample.cycling.distance);
                segment->points.append(point);
            }
            track->segments.append(segment);
        }
        if (!track->segments.isEmpty())
            documentFor(QDateTime(group.date, QTime(0, 0), Qt::LocalTime))->tracks.append(track);
    }
    const auto rawLinks = appendWaypoints(waypoints, documentFor);
    return {documents, rawLinks};
}
