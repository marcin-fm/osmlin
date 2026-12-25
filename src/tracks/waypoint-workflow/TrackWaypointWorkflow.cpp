#include <OsmAndCore/QtExtensions.h>

#include "TrackWaypointWorkflow.h"

#include "tracks/TrackWaypoints.h"
#include "tracks/Tracks.h"
#include "tracks/library/GpxTrackLoader.h"

#include <QFileInfo>

#include <algorithm>

bool TrackWaypointWorkflow::setVisitedAt(int row, int waypoint, qint64 visitedAt)
{
    auto &tracks = m_tracks;
    if (row < 0 || row >= tracks.rowCount())
        return false;
    auto &track = tracks.m_tracks[row];
    const auto identity = track.identity;
    auto match = std::find_if(track.waypoints.begin(), track.waypoints.end(), [waypoint](const Tracks::Waypoint &point) {
        return point.index == waypoint;
    });
    if (match == track.waypoints.end())
        return false;
    const auto path = tracks.managedFilePath(track.file);
    const auto update = TrackWaypoints::setVisitedAt(tracks.m_directory, path, waypoint, match->name,
                                                      match->category, match->location, visitedAt);
    switch (update.result) {
    case TrackWaypoints::VisitResult::Missing:
        tracks.setError(tracks.tr("The GPX waypoint no longer exists."));
        return false;
    case TrackWaypoints::VisitResult::Changed:
        tracks.setError(tracks.tr("The GPX waypoint has changed."));
        return false;
    case TrackWaypoints::VisitResult::DirectoryFailed:
        tracks.setError(tracks.tr("Could not create the tracks directory."));
        return false;
    case TrackWaypoints::VisitResult::SaveFailed:
        tracks.setError(tracks.tr("Could not save the GPX track."));
        return false;
    case TrackWaypoints::VisitResult::Saved:
        break;
    }
    match->passed = visitedAt != 0;
    match->visitedAt = visitedAt;
    const QFileInfo info(path);
    track.modified = info.lastModified().toMSecsSinceEpoch();
    track.fileSize = info.size();
    track.created = GpxTrackLoader::creationTime(*update.document);
    tracks.setError({});
    const int currentRow = tracks.rowForIdentity(identity.toString());
    if (currentRow >= 0)
        emit tracks.dataChanged(tracks.index(currentRow), tracks.index(currentRow));
    emit tracks.waypointsChanged();
    return true;
}

bool TrackWaypointWorkflow::add(const QString &fileName, const QPointF &location, const QString &name,
                                const QString &category, const QString &description,
                                const QVariantMap &appearance)
{
    QVariantMap point{{QStringLiteral("location"), location},
        {QStringLiteral("name"), name}, {QStringLiteral("category"), category},
        {QStringLiteral("description"), description}};
    for (auto it = appearance.cbegin(); it != appearance.cend(); ++it)
        point.insert(it.key(), it.value());
    return edit(fileName, {}, point);
}

bool TrackWaypointWorkflow::update(const QString &fileName, const QVariantMap &original, const QString &name,
                                   const QString &category, const QString &description,
                                   const QVariantMap &appearance)
{
    if (original.isEmpty())
        return false;
    QVariantMap point{{QStringLiteral("location"), original.value(QStringLiteral("location"))},
        {QStringLiteral("name"), name}, {QStringLiteral("category"), category},
        {QStringLiteral("description"), description}};
    for (const auto &key : {QStringLiteral("color"), QStringLiteral("icon"), QStringLiteral("background"), QStringLiteral("address")})
        point.insert(key, appearance.value(key, original.value(key)));
    return edit(fileName, original, point);
}

bool TrackWaypointWorkflow::remove(const QString &fileName, const QVariantMap &original)
{
    return !original.isEmpty() && edit(fileName, original, {});
}

bool TrackWaypointWorkflow::setGroupVisible(const QString &fileName, const QString &group, bool visible)
{
    auto &tracks = m_tracks;
    const int row = tracks.rowForFile(fileName);
    const auto path = tracks.managedFilePath(fileName);
    if (row < 0 || path.isEmpty()) return false;
    const auto &track = tracks.m_tracks.at(row);
    if (std::none_of(track.waypoints.cbegin(), track.waypoints.cend(),
                     [&](const Tracks::Waypoint &point) { return point.category == group; })) {
        tracks.setError(tracks.tr("The waypoint group no longer exists."));
        return false;
    }
    if (TrackWaypoints::setGroupHidden(path, group, !visible) != TrackWaypoints::Result::Saved) {
        tracks.setError(tracks.tr("Could not save the GPX track."));
        return false;
    }
    tracks.reloadAfterEdit(row, path);
    emit tracks.waypointsChanged();
    emit tracks.visibilityChanged();
    return true;
}

bool TrackWaypointWorkflow::updateGroup(const QString &fileName, const QString &group, const QVariantMap &changes)
{
    auto &tracks = m_tracks;
    const int row = tracks.rowForFile(fileName);
    const auto path = tracks.managedFilePath(fileName);
    if (row < 0 || path.isEmpty() || changes.isEmpty()) return false;
    const auto &track = tracks.m_tracks.at(row);
    QStringList categories;
    for (const auto &point : track.waypoints)
        categories.append(point.category);
    TrackWaypoints::GroupEdit edit;
    switch (TrackWaypoints::planGroupEdit(group, changes, categories,
                                          track.overview.value(QStringLiteral("waypoints")).toList(), edit)) {
    case TrackWaypoints::GroupPlanResult::DuplicateName:
        tracks.setError(tracks.tr("A waypoint group with this name already exists."));
        return false;
    case TrackWaypoints::GroupPlanResult::InvalidColor:
        tracks.setError(tracks.tr("Enter a color such as #e6a530."));
        return false;
    case TrackWaypoints::GroupPlanResult::Ready:
        break;
    }
    const auto result = TrackWaypoints::writeGroupEdit(path, edit);
    if (result != TrackWaypoints::Result::Saved) {
        tracks.setError(result == TrackWaypoints::Result::Changed ? tracks.tr("The GPX waypoint has changed.")
                                                                  : tracks.tr("Could not save the GPX track."));
        return false;
    }
    tracks.reloadAfterEdit(row, path);
    emit tracks.waypointsChanged();
    emit tracks.visibilityChanged();
    return true;
}

bool TrackWaypointWorkflow::edit(const QString &fileName, const QVariantMap &original,
                                 const QVariantMap &replacement)
{
    auto &tracks = m_tracks;
    const int row = tracks.rowForFile(fileName);
    const auto path = tracks.managedFilePath(fileName);
    if (row < 0 || path.isEmpty()) {
        tracks.setError(tracks.tr("The saved GPX track is no longer available."));
        return false;
    }

    const auto &track = tracks.m_tracks.at(row);
    const bool lastGeometry = track.waypoints.size() == 1
        && track.segments.isEmpty() && !track.canJoinSegments;
    switch (TrackWaypoints::edit(path, original, replacement, lastGeometry)) {
    case TrackWaypoints::EditResult::Changed:
        tracks.setError(tracks.tr("The GPX waypoint has changed."));
        return false;
    case TrackWaypoints::EditResult::LastGeometry:
        tracks.setError(tracks.tr("Delete the track to remove its only waypoint."));
        return false;
    case TrackWaypoints::EditResult::InvalidColor:
        tracks.setError(tracks.tr("Enter a color such as #e6a530."));
        return false;
    case TrackWaypoints::EditResult::InvalidLocation:
        tracks.setError(tracks.tr("The waypoint location is invalid."));
        return false;
    case TrackWaypoints::EditResult::Failed:
        tracks.setError(tracks.tr("Could not save the GPX track."));
        return false;
    case TrackWaypoints::EditResult::Saved:
        break;
    }

    tracks.reloadAfterEdit(row, path);
    emit tracks.waypointsChanged();
    return true;
}
