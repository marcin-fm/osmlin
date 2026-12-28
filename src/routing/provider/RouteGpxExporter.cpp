#include <OsmAndCore/QtExtensions.h>

#include "RouteGpxExporter.h"
#include "routing/RouteGeometry.h"

#include <OsmAndCore/Utilities.h>
#include <routeDataBundle.h>
#include <routeDataResources.h>
#include <routePlannerFrontEnd.h>

#include <QCoreApplication>
#include <QGeoCoordinate>

#include <cmath>
#include <limits>

namespace {
using Gpx = OsmAnd::GpxDocument;
using Extension = OsmAnd::GpxExtensions::GpxExtension;
using NativeSegments = RouteGpxExporter::NativeSegments;
QGeoCoordinate geoCoordinate(const QPointF &point) { return {point.y(), point.x()}; }
}

namespace RouteGpxExporter {
std::shared_ptr<Gpx::RouteSegment> savedSegment(const QHash<QString, QString> &attributes)
{
    auto saved = std::make_shared<Gpx::RouteSegment>();
    saved->id = attributes.value(QStringLiteral("id"));
    saved->length = attributes.value(QStringLiteral("length"));
    saved->startTrackPointIndex = attributes.value(QStringLiteral("startTrkptIdx"));
    saved->segmentTime = attributes.value(QStringLiteral("segmentTime"));
    saved->speed = attributes.value(QStringLiteral("speed"));
    saved->turnType = attributes.value(QStringLiteral("turnType"));
    saved->skipTurn = attributes.value(QStringLiteral("skipTurn"));
    saved->turnLanes = attributes.value(QStringLiteral("turnLanes"));
    saved->turnAngle = attributes.value(QStringLiteral("turnAngle"));
    saved->types = attributes.value(QStringLiteral("types"));
    saved->pointTypes = attributes.value(QStringLiteral("pointTypes"));
    saved->names = attributes.value(QStringLiteral("names"));
    return saved;
}

// RouteExporter generates the track points and types needed by RouteImporter.
// Each bundle after the first shares its starting point with the preceding bundle.
std::shared_ptr<Gpx::TrkSegment> exportSegment(const NativeSegments &segments,
                                              std::vector<int> routePoints)
{
    auto result = std::make_shared<Gpx::TrkSegment>();
    auto resources = std::make_shared<RouteDataResources>(std::vector<Location>(), routePoints);
    auto route = std::make_shared<Extension>();
    route->name = QStringLiteral("route");
    auto types = std::make_shared<Extension>();
    types->name = QStringLiteral("types");

    for (const auto &segment : segments)
        segment->collectTypes(resources);
    for (const auto &segment : segments)
        segment->collectNames(resources);

    for (const auto &segment : segments) {
        const auto startIndex = resources->getCurrentSegmentStartLocationIndex();
        auto bundle = std::make_shared<RouteDataBundle>(resources);
        segment->writeToBundle(bundle);
        auto entry = std::make_shared<Extension>();
        entry->name = QStringLiteral("segment");
        for (const auto &[key, value] : bundle->data) {
            // These are the fields copied by OsmAnd's GpxUtilities.RouteSegment.
            if (key != "pointNames")
                entry->attributes.insert(QString::fromStdString(key), QString::fromStdString(value));
        }
        route->subextensions.append(entry);
        result->routeSegments.append(savedSegment(entry->attributes));

        const auto first = segment->getStartPointIndex();
        const auto last = segment->getEndPointIndex();
        const auto direction = first <= last ? 1 : -1;
        const auto heights = segment->object->calculateHeightArray();
        const auto start = startIndex >= result->points.size() ? first : first + direction;
        for (int i = start; i != last + direction; i += direction) {
            auto point = std::make_shared<Gpx::WptPt>();
            const auto location = segment->getPoint(i);
            point->position = {location.lat, location.lon};
            point->speed = segment->segmentSpeed;
            const auto heightIndex = 2 * static_cast<size_t>(i) + 1;
            if (heightIndex < heights.size())
                point->elevation = heights.at(heightIndex);
            result->points.append(point);
        }
    }

    for (const auto &rule : resources->insertOrder) {
        auto entry = std::make_shared<Extension>();
        entry->name = QStringLiteral("type");
        auto saved = std::make_shared<Gpx::RouteType>();
        saved->tag = QString::fromStdString(rule.getTag());
        saved->value = QString::fromStdString(rule.getValue());
        entry->attributes.insert(QStringLiteral("t"), saved->tag);
        entry->attributes.insert(QStringLiteral("v"), saved->value);
        types->subextensions.append(entry);
        result->routeTypes.append(saved);
    }
    if (!types->subextensions.isEmpty()) {
        result->extensions.append(route);
        result->extensions.append(types);
    }
    return result;
}

void addApproximationTimes(Gpx::TrkSegment &track, const NativeSegments &segments, const QDateTime &start)
{
    if (!start.isValid() || start.toMSecsSinceEpoch() <= 0 || track.points.isEmpty())
        return;

    // Keep the source anchor even when the generated geometry cannot be timed.
    track.points.first()->timestamp = start;
    QList<qint64> elapsed;
    elapsed.reserve(track.points.size());
    elapsed.append(0);
    QList<float> speeds;
    speeds.reserve(track.points.size());
    const auto maximumElapsed = std::numeric_limits<qint64>::max() - start.toMSecsSinceEpoch();
    std::shared_ptr<RouteSegmentResult> previous;
    for (const auto &road : segments) {
        const auto speed = road->segmentSpeed;
        const auto edges = std::abs(road->getEndPointIndex() - road->getStartPointIndex());
        const bool gap = previous && !road->continuesBeyondRouteSegment(previous);
        const auto exportedEdges = edges + (gap ? 1 : 0);
        if (edges == 0 || !std::isfinite(speed) || exportedEdges > track.points.size() - elapsed.size())
            return;
        for (int edge = 0; edge < exportedEdges; ++edge) {
            const auto &a = track.points.at(elapsed.size() - 1)->position;
            const auto &b = track.points.at(elapsed.size())->position;
            const auto distance = OsmAnd::Utilities::distance(a.longitude, a.latitude, b.longitude, b.latitude);
            // Android times the gap at the next road's speed. The connector's
            // first point still belongs to the preceding road.
            const auto duration = speed > 0 ? distance / speed * 1000.0 : 0.0;
            if (!std::isfinite(duration) || duration >= double(maximumElapsed - elapsed.last()))
                return;
            speeds.append(gap && edge == 0 ? previous->segmentSpeed : speed);
            elapsed.append(elapsed.last() + static_cast<qint64>(duration));
        }
        previous = road;
    }
    if (elapsed.size() != track.points.size() || speeds.isEmpty())
        return;

    // Shared endpoints use the next road's speed, as on Android.
    speeds.append(speeds.last());
    for (qsizetype i = 0; i < elapsed.size(); ++i) {
        track.points[i]->timestamp = start.addMSecs(elapsed.at(i));
        track.points[i]->speed = speeds.at(i);
    }
}

void setPointExtension(Gpx::WptPt &point, const QString &name, const QString &value)
{
    auto extension = std::make_shared<Extension>();
    extension->name = name;
    extension->value = value;
    point.addExtension(extension);
}

}

std::shared_ptr<OsmAnd::GpxDocument> RouteGpxExporter::exportMeasurement(const QList<QPointF> &points,
                                                       const QList<QString> &profiles,
                                                        const QList<RouteProvider::Route> &legs,
                                                       const QDateTime &approximationStart)
{
    auto document = std::make_shared<Gpx>();
    if (points.size() < 2)
        return document;

    NativeSegments segments;
    // The route bundle indices overlap adjacent roads, except at control points.
    std::vector<int> routePoints;
    int pointCount = 0;
    const auto straight = [](const QPointF &start, const QPointF &end) {
        return RoutePlannerFrontEnd::generateStraightLineSegment(RouteProvider::profileSpeed({}),
            {{start.y(), start.x()}, {end.y(), end.x()}});
    };
    for (qsizetype i = 0; i < legs.size(); ++i) {
        routePoints.push_back(pointCount);
        const auto &leg = legs.at(i);
        if (!leg.geometry || leg.geometry->segments.empty()) {
            segments.push_back(straight(points.at(i), points.at(i + 1)));
            pointCount += 2;
            continue;
        }
        bool first = true;
        for (const auto &segment : leg.geometry->segments) {
            if (!first && !segment->continuesBeyondRouteSegment(segments.back())) {
                const auto end = segments.back()->getEndPoint();
                const auto start = segment->getStartPoint();
                segments.push_back(straight(QPointF(end.lon, end.lat), QPointF(start.lon, start.lat)));
                ++pointCount;
            }
            segments.push_back(segment);
            pointCount += std::abs(segment->getEndPointIndex() - segment->getStartPointIndex()) + (first ? 1 : 0);
            first = false;
        }
    }
    routePoints.push_back(pointCount - 1);

    const auto exported = RouteGpxExporter::exportSegment(segments, routePoints);
    if (approximationStart.isValid() && approximationStart.toMSecsSinceEpoch() > 0
        && !exported->points.isEmpty()) {
        if (legs.size() == 1 && legs.first().geometry && !legs.first().geometry->segments.empty())
            addApproximationTimes(*exported, legs.first().geometry->segments, approximationStart);
        else
            exported->points.first()->timestamp = approximationStart;
    }
    auto track = std::make_shared<Gpx::Track>();
    track->segments.append(exported);
    document->tracks.append(track);
    auto route = std::make_shared<Gpx::Route>();
    for (qsizetype i = 0; i < points.size(); ++i) {
        auto point = std::make_shared<Gpx::WptPt>();
        point->position = {points.at(i).y(), points.at(i).x()};
        setPointExtension(*point, QStringLiteral("trkpt_idx"), QString::number(routePoints.at(i)));
        if (!profiles.at(i).isEmpty())
            setPointExtension(*point, QStringLiteral("profile"), profiles.at(i));
        route->points.append(point);
    }
    document->routes.append(route);
    return document;
}
