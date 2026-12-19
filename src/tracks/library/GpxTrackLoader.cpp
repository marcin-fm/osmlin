#include <OsmAndCore/QtExtensions.h>

#include "GpxTrackLoader.h"
#include "tracks/TrackActivity.h"
#include "tracks/analysis/TrackAnalysis.h"
#include "tracks/analysis/TrackIntervals.h"
#include "tracks/appearance/TrackAppearancePolicy.h"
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
using TrackAppearancePolicy::validatedSplit;
using TrackRenderGeometry::appendSegments;
using TrackRenderGeometry::gpxColor;

namespace {
const auto creationDate = QStringLiteral("creation_date");
const auto visitedDate = QStringLiteral("visited_date");
const auto splitTypeKey = QStringLiteral("type");
const auto splitIntervalKey = QStringLiteral("interval");
const auto distanceSplit = QStringLiteral("distance");
const auto slopeSplit = QStringLiteral("uphill_downhill");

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
    const auto importedPalette = extensions.value(QStringLiteral("color_palette")).toString();
    if (!importedPalette.isEmpty())
        result.appearance.insert(QStringLiteral("gradientPalette"), importedPalette);
    const auto importedColoring = extensions.value(QStringLiteral("coloring_type")).toString();
    const auto prefix = QStringLiteral("route_info_");
    const auto coloring = importedColoring.startsWith(prefix)
        ? QStringLiteral("routeInfo_") + importedColoring.mid(prefix.size()) : importedColoring;
    if (coloring == QStringLiteral("speed") || coloring == QStringLiteral("slope")
        || TrackAppearancePolicy::routeInfoColoring(coloring))
        result.appearance.insert(QStringLiteral("coloring"), coloring);
    else if (coloring == QStringLiteral("altitude"))
        result.appearance.insert(QStringLiteral("coloring"), QStringLiteral("elevation"));
    else if (coloring.startsWith(QStringLiteral("routeInfo_")))
        result.appearance.insert(QStringLiteral("unsupportedColoring"), importedColoring);
    const auto importedColor = extensions.value(QStringLiteral("color")).toString();
    if (QColor::isValidColorName(importedColor))
        result.appearance.insert(QStringLiteral("color"), importedColor);
    const auto importedWidth = extensions.value(QStringLiteral("width")).toString();
    if (!importedWidth.isEmpty() && Tracks::isValidWidth(importedWidth))
        result.appearance.insert(QStringLiteral("width"), importedWidth);
    for (const auto &entry : {qMakePair("show_arrows", "showArrows"),
                              qMakePair("show_start_finish", "showStartFinish")}) {
        const auto key = QString::fromLatin1(entry.first);
        if (extensions.contains(key))
            result.appearance.insert(QString::fromLatin1(entry.second),
                                     extensions.value(key).toString().compare(QStringLiteral("true"), Qt::CaseInsensitive) == 0);
    }
    for (const auto &entry : {qMakePair("line_3d_visualization_by_type", "visualization"),
                              qMakePair("line_style", "lineStyle"),
                              qMakePair("line_3d_visualization_position_type", "linePosition"),
                              qMakePair("line_3d_visualization_wall_color_type", "wallColor"),
                              qMakePair("vertical_exaggeration_scale", "exaggeration"),
                              qMakePair("elevation_meters", "fixedHeight")}) {
        const auto key = QString::fromLatin1(entry.first);
        if (extensions.contains(key)) {
            auto value = extensions.value(key).toString();
            if (value == QStringLiteral("none") && key.endsWith(QStringLiteral("by_type")))
                value.clear();
            if (key.endsWith(QStringLiteral("by_type"))) {
                if (value == QStringLiteral("shared_string_speed"))
                    value = QStringLiteral("speed");
                else if (value == QStringLiteral("map_widget_ant_heart_rate"))
                    value = QStringLiteral("heart_rate");
                else if (value == QStringLiteral("map_widget_ant_bicycle_cadence"))
                    value = QStringLiteral("cadence");
                else if (value == QStringLiteral("map_widget_ant_bicycle_power"))
                    value = QStringLiteral("power");
                else if (value == QStringLiteral("shared_string_temperature"))
                    value = QStringLiteral("temperature");
            }
            result.appearance.insert(QString::fromLatin1(entry.second), value);
        }
    }
    result.importedAppearance = result.appearance;
    const auto width = extensions.value(QStringLiteral("width")).toString();
    result.importedSplit = validatedSplit(extensions.value(QStringLiteral("split_type")).toString().toLower(),
                                          extensions.value(QStringLiteral("split_interval")).toDouble());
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
    if (!segmentChoices.isEmpty()) {
        const auto revision = QCryptographicHash::hash(snapshot.data(), QCryptographicHash::Sha256).toHex();
        for (auto &entry : segmentChoices) {
            auto choice = entry.toMap();
            choice.insert(QStringLiteral("segmentCount"), segmentIndex);
            choice.insert(QStringLiteral("revision"), revision);
            entry = choice;
        }
    }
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
    QVariantList waypoints;
    QList<QGeoCoordinate> waypointCoordinates;
    QVariantMap groupAppearance;
    for (auto group = document->pointsGroups.cbegin(); group != document->pointsGroups.cend(); ++group) {
        if (!group.value())
            continue;
        if (group.value()->hidden)
            result.hiddenWaypointGroups.insert(group.key());
        const auto &style = *group.value();
        groupAppearance.insert(group.key(), QVariantMap{
            {QStringLiteral("color"), style.color == OsmAnd::ColorARGB()
                 ? QString() : QColor::fromRgba(style.color.argb).name(QColor::HexArgb)},
            {QStringLiteral("icon"), style.iconName},
            {QStringLiteral("background"), style.backgroundType}});
    }
    for (int index = 0; index < document->points.size(); ++index) {
        const auto &point = document->points.at(index);
        const auto &position = point->position;
        const QGeoCoordinate coordinate(position.latitude, position.longitude);
        if (coordinate.isValid()) {
            const QPointF location(position.longitude, position.latitude);
            const auto values = point->getValues();
            const auto created = QDateTime::fromString(values.value(creationDate).toString(), Qt::ISODate);
            const auto visited = QDateTime::fromString(values.value(visitedDate).toString(), Qt::ISODate);
            result.waypoints.append({index, point->name, point->type, location, visited.isValid(),
                                     created.isValid() ? created.toMSecsSinceEpoch() : 0,
                                     visited.isValid() ? visited.toMSecsSinceEpoch() : 0});
            waypointCoordinates.append(coordinate);
            waypoints.append(QVariantMap{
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
    result.bounds = QGeoRectangle(analysis.coordinates.isEmpty() ? waypointCoordinates : analysis.coordinates);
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
        {QStringLiteral("waypointGroupAppearance"), groupAppearance},
        {QStringLiteral("description"), document->metadata ? document->metadata->description : QString()},
        {QStringLiteral("activity"), TrackActivity::label(result.activity)},
        {QStringLiteral("hasGpsTrack"), rawNonemptySegments > 0},
        {QStringLiteral("filterColor"), color
             ? (QColor::fromRgba(color).alpha() == 255
                 ? QColor::fromRgba(color).name(QColor::HexRgb).toUpper()
                 : QColor::fromRgba(color).name(QColor::HexArgb).toUpper()) : QString()},
        {QStringLiteral("filterWidth"), width},
        {QStringLiteral("waypoints"), waypoints},
        {QStringLiteral("segmentChoices"), segmentChoices},
        {QStringLiteral("canJoinSegments"), result.canJoinSegments},
        {QStringLiteral("joinSegments"), result.joinSegments},
        {QStringLiteral("hasMultiplePaths"), choices.size() > 1
            && (navigableSegments > 1 || document->routes.size() > 1)},
        {QStringLiteral("navigationChoices"), choices}});
    if (chart)
        *chart = analysis.chart();
    if (intervals) {
        const auto type = split->value(splitTypeKey).toString();
        *intervals = type == slopeSplit ? TrackIntervals::slopeIntervals(analysis.sections)
            : TrackIntervals::intervals(analysis.sections, split->value(splitIntervalKey).toDouble(), type == distanceSplit);
    }
    return result;
}
