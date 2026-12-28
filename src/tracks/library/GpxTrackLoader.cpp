#include <OsmAndCore/QtExtensions.h>

#include "GpxTrackLoader.h"
#include "tracks/TrackActivity.h"
#include "tracks/analysis/TrackAnalysis.h"
#include "tracks/analysis/TrackAnalysisService.h"
#include "tracks/appearance/GpxAppearanceImport.h"
#include "tracks/rendering/TrackRenderGeometry.h"
#include "tracks/route-info/RouteInfoSegments.h"

#include <OsmAndCore/GpxDocument.h>
#include <QBuffer>
#include <QColor>
#include <QCryptographicHash>
#include <QDateTime>
#include <QFile>
#include <QFileInfo>
#include <cmath>

using Gpx = OsmAnd::GpxDocument;
using TrackRenderGeometry::appendSegments;
using TrackRenderGeometry::gpxColor;

namespace {
const auto creationDate = QStringLiteral("creation_date");
const auto visitedDate = QStringLiteral("visited_date");

qint64 lastPointTime(const QList<OsmAnd::Ref<Gpx::WptPt>> &points)
{
    for (auto point = points.crbegin(); point != points.crend(); ++point) {
        if ((*point)->timestamp.isValid() && (*point)->timestamp.toMSecsSinceEpoch() > 0)
            return (*point)->timestamp.toMSecsSinceEpoch();
    }
    return 0;
}


}

qint64 GpxTrackLoader::creationTime(const Gpx &document)
{
    if (document.metadata && document.metadata->timestamp.isValid()
        && document.metadata->timestamp.toMSecsSinceEpoch() > 0) {
        return document.metadata->timestamp.toMSecsSinceEpoch();
    }
    for (auto track = document.tracks.crbegin(); track != document.tracks.crend(); ++track) {
        const auto &segments = (*track)->segments;
        for (auto segment = segments.crbegin(); segment != segments.crend(); ++segment) {
            if (const auto time = lastPointTime((*segment)->points); time > 0)
                return time;
        }
    }
    for (auto route = document.routes.crbegin(); route != document.routes.crend(); ++route) {
        if (const auto time = lastPointTime((*route)->points); time > 0)
            return time;
    }
    return lastPointTime(document.points);
}

namespace {
struct WaypointMetadata {
    QVariantList rows;
    QList<QGeoCoordinate> coordinates;
    QVariantMap groups;
};

WaypointMetadata importWaypoints(const Gpx &document, QSet<QString> &hiddenGroups,
                                 QList<Tracks::Waypoint> &points)
{
    WaypointMetadata metadata;
    for (auto group = document.pointsGroups.cbegin(); group != document.pointsGroups.cend(); ++group) {
        if (!group.value())
            continue;
        if (group.value()->hidden)
            hiddenGroups.insert(group.key());
        const auto &style = *group.value();
        metadata.groups.insert(group.key(), QVariantMap{
            {QStringLiteral("color"), style.color == OsmAnd::ColorARGB()
                 ? QString() : QColor::fromRgba(style.color.argb).name(QColor::HexArgb)},
            {QStringLiteral("icon"), style.iconName},
            {QStringLiteral("background"), style.backgroundType}});
    }
    for (int index = 0; index < document.points.size(); ++index) {
        const auto &point = document.points.at(index);
        const auto &position = point->position;
        const QGeoCoordinate coordinate(position.latitude, position.longitude);
        if (coordinate.isValid()) {
            const QPointF location(position.longitude, position.latitude);
            const auto values = point->getValues();
            const auto created = QDateTime::fromString(values.value(creationDate).toString(), Qt::ISODate);
            const auto visited = QDateTime::fromString(values.value(visitedDate).toString(), Qt::ISODate);
            points.append({index, point->name, point->type, location, visited.isValid(),
                           created.isValid() ? created.toMSecsSinceEpoch() : 0,
                           visited.isValid() ? visited.toMSecsSinceEpoch() : 0});
            metadata.coordinates.append(coordinate);
            metadata.rows.append(QVariantMap{
                {QStringLiteral("index"), index},
                {QStringLiteral("name"), point->name},
                {QStringLiteral("category"), point->type},
                {QStringLiteral("description"), point->description},
                {QStringLiteral("color"), values.value(QStringLiteral("color")).toString()},
                {QStringLiteral("icon"), values.value(QStringLiteral("icon")).toString()},
                {QStringLiteral("background"), values.value(QStringLiteral("background")).toString()},
                {QStringLiteral("address"), values.value(QStringLiteral("address")).toString()},
                {QStringLiteral("location"), location}});
        }
    }
    return metadata;
}

void finalizeSegmentChoices(QVariantList &choices, int rawCount, const QByteArray &contents)
{
    if (choices.isEmpty())
        return;
    const auto revision = QCryptographicHash::hash(contents, QCryptographicHash::Sha256).toHex();
    for (auto &entry : choices) {
        auto choice = entry.toMap();
        choice.insert(QStringLiteral("segmentCount"), rawCount);
        choice.insert(QStringLiteral("revision"), revision);
        entry = choice;
    }
}
}

Tracks::Track GpxTrackLoader::load(const QString &file, QVariantMap *chart,
                          const QVariantMap *split, QVariantMap *intervals, bool joinSegments)
{
    Tracks::Track result;
    QFile input(file);
    if (!input.open(QIODevice::ReadOnly))
        return result;

    // The edit token and segment indexes must describe the same file contents.
    const bool includeSegmentChoices = !chart && !intervals;
    QBuffer snapshot;
    if (includeSegmentChoices) {
        const auto contents = input.readAll();
        if (input.error() != QFileDevice::NoError)
            return result;
        snapshot.setData(contents);
        snapshot.open(QIODevice::ReadOnly);
    }
    const auto document = OsmAnd::GpxDocument::loadFrom(includeSegmentChoices
        ? static_cast<QIODevice &>(snapshot) : static_cast<QIODevice &>(input));
    if (!document)
        return result;

    const QFileInfo info(file);
    result.file = info.fileName();
    result.name = info.completeBaseName();
    result.modified = info.lastModified().toMSecsSinceEpoch();
    result.fileSize = info.size();
    result.created = creationTime(*document);
    const auto color = gpxColor(*document, 0);
    const auto extensions = document->getValues();
    const auto importedAppearance = GpxAppearanceImport::fromExtensions(extensions);
    result.appearance = importedAppearance.appearance;
    result.importedAppearance = result.appearance;
    const auto width = extensions.value(QStringLiteral("width")).toString();
    result.importedSplit = importedAppearance.split;
    TrackAnalysis analysis;
    analysis.collectSamples = chart || intervals;
    analysis.chartIncludeSectionGaps = !joinSegments;
    QVariantList choices;
    QVariantList segmentChoices;
    int segmentIndex = 0;
    int nonemptySegments = 0;
    int rawNonemptySegments = 0;
    QGeoCoordinate firstNonemptyStart;
    QGeoCoordinate firstMultiPointStart;
    int routeSegmentIndex = 0;
    QList<OsmAnd::Ref<Gpx::WptPt>> generalPoints;
    QList<RouteInfoRange> joinedRouteInfo;
    bool joinedRouteInfoComplete = true;
    // SelectedGpxFile uses track segments first and falls back to routes.
    for (const auto &track : document->tracks) {
        const auto trackColor = gpxColor(*track, color);
        for (const auto &segment : track->segments) {
            if (!segment->points.isEmpty()) {
                ++rawNonemptySegments;
                const auto &position = segment->points.first()->position;
                const QGeoCoordinate start(position.latitude, position.longitude);
                if (rawNonemptySegments == 1)
                    firstNonemptyStart = start;
                if (segment->points.size() > 1 && !firstMultiPointStart.isValid())
                    firstMultiPointStart = start;
            }
            const auto previousCount = result.segments.size();
            const auto previousPoints = analysis.coordinates.size();
            appendSegments(result.segments, analysis, segment->points, gpxColor(*segment, trackColor), width);
            QList<int> routePointIndexes;
            if (!segment->points.isEmpty() && routeSegmentIndex < document->routes.size()
                && document->routes.at(routeSegmentIndex)) {
                routePointIndexes = RouteInfoSegments::routePointIndexes(document->routes.at(routeSegmentIndex)->points);
            }
            const auto routeInfo = RouteInfoSegments::decode(*segment, routePointIndexes);
            if (routeInfo) {
                for (auto i = previousCount; i < result.segments.size(); ++i)
                    result.segments[i].routeInfo = *routeInfo;
            }
            if (!segment->points.isEmpty())
                ++routeSegmentIndex;
            if (analysis.coordinates.size() > previousPoints) {
                ++nonemptySegments;
                if (joinSegments) {
                    if (!generalPoints.isEmpty()) {
                        const auto &previous = generalPoints.last()->position;
                        const auto &next = segment->points.first()->position;
                        if (previous.latitude != next.latitude || previous.longitude != next.longitude)
                            joinedRouteInfoComplete = false;
                    }
                    if (!RouteInfoSegments::appendCovered(joinedRouteInfo, routeInfo, segment->points.size(),
                                                          generalPoints.size())) {
                        joinedRouteInfoComplete = false;
                    }
                    generalPoints.append(segment->points);
                }
                if (includeSegmentChoices) {
                    segmentChoices.append(QVariantMap{
                        {QStringLiteral("label"), segment->name.isEmpty()
                            ? Tracks::tr("Segment %1").arg(segmentIndex + 1) : segment->name},
                        {QStringLiteral("segment"), segmentIndex}});
                }
            }
            if (result.segments.size() > previousCount) {
                choices.append(QVariantMap{
                    {QStringLiteral("label"), segment->name.isEmpty()
                        ? Tracks::tr("Segment %1").arg(choices.size() + 1) : segment->name},
                    {QStringLiteral("segment"), segmentIndex},
                    {QStringLiteral("route"), -1}});
            }
            ++segmentIndex;
            for (const auto &bundle : segment->routeSegments) {
                const double seconds = bundle->segmentTime.toDouble();
                if (std::isfinite(seconds) && seconds > 0)
                    analysis.expectedSeconds += seconds;
            }
        }
    }
    const auto navigableSegments = choices.size();
    finalizeSegmentChoices(segmentChoices, segmentIndex, snapshot.data());
    if (!analysis.coordinates.isEmpty())
        result.analysisStart = analysis.coordinates.constFirst();
    result.historyAnalysisStart = rawNonemptySegments > 1 ? firstNonemptyStart : firstMultiPointStart;
    result.canJoinSegments = nonemptySegments > 1;
    result.joinSegments = result.canJoinSegments && joinSegments;
    const bool useRoutes = nonemptySegments == 0;
    if (result.joinSegments) {
        const auto expectedSeconds = analysis.expectedSeconds;
        analysis = {};
        analysis.expectedSeconds = expectedSeconds;
        analysis.collectSamples = chart || intervals;
        result.segments.clear();
        appendSegments(result.segments, analysis, generalPoints, color, width);
        if (joinedRouteInfoComplete)
            for (auto &segment : result.segments)
                segment.routeInfo = joinedRouteInfo;
    }
    if (useRoutes) {
        analysis = {};
        analysis.collectSamples = chart || intervals;
    }
    int routeIndex = 0;
    for (const auto &route : document->routes) {
        if (useRoutes)
            appendSegments(result.segments, analysis, route->points, gpxColor(*route, color), width);
        if (route->points.size() > 1) {
            choices.append(QVariantMap{
                {QStringLiteral("label"), route->name.isEmpty() ? Tracks::tr("Route %1").arg(routeIndex + 1) : route->name},
                {QStringLiteral("segment"), -1},
                {QStringLiteral("route"), routeIndex}});
        }
        ++routeIndex;
    }
    const auto waypoints = importWaypoints(*document, result.hiddenWaypointGroups, result.waypoints);
    result.bounds = QGeoRectangle(analysis.coordinates.isEmpty() ? waypoints.coordinates : analysis.coordinates);
    if (!result.segments.isEmpty()) {
        result.start = result.segments.first().points.first();
    } else if (!analysis.coordinates.isEmpty()) {
        const auto &start = analysis.coordinates.first();
        result.start = {start.longitude(), start.latitude()};
    } else if (!result.waypoints.isEmpty()) {
        result.start = result.waypoints.first().location;
    }
    result.activity = TrackActivity::read(file);
    analysis.finishElevationSection();
    result.overview = analysis.summary(result.canJoinSegments && !result.joinSegments);
    result.overview.insert(QVariantMap{
        {QStringLiteral("waypointGroupAppearance"), waypoints.groups},
        {QStringLiteral("description"), document->metadata ? document->metadata->description : QString()},
        {QStringLiteral("activity"), TrackActivity::label(result.activity)},
        {QStringLiteral("hasGpsTrack"), rawNonemptySegments > 0},
        {QStringLiteral("filterColor"), color
             ? (QColor::fromRgba(color).alpha() == 255
                 ? QColor::fromRgba(color).name(QColor::HexRgb).toUpper()
                 : QColor::fromRgba(color).name(QColor::HexArgb).toUpper()) : QString()},
        {QStringLiteral("filterWidth"), width},
        {QStringLiteral("waypoints"), waypoints.rows},
        {QStringLiteral("segmentChoices"), segmentChoices},
        {QStringLiteral("canJoinSegments"), result.canJoinSegments},
        {QStringLiteral("joinSegments"), result.joinSegments},
        {QStringLiteral("hasMultiplePaths"), choices.size() > 1
            && (navigableSegments > 1 || document->routes.size() > 1)},
        {QStringLiteral("navigationChoices"), choices}});
    if (chart)
        *chart = analysis.chart();
    if (intervals) {
        *intervals = TrackAnalysisService::intervals(analysis, *split);
    }
    return result;
}
