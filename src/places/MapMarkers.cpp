#include <OsmAndCore/QtExtensions.h>
#include "MapMarkers.h"
#include "LinkedGpxArchive.h"
#include "settings/UnitFormatter.h"
#include "Favorites.h"
#include "tracks/Tracks.h"

#include <OsmAndCore/GpxDocument.h>

#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QGeoCoordinate>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QSaveFile>
#include <QScopedValueRollback>
#include <QTimeZone>
#include <QUuid>

#include <algorithm>
#include <array>
#include <cmath>

namespace {
// MapMarker.colorsIds in the Android app.
constexpr std::array<QRgb, 7> colors{
    0xff2196f3, 0xff73b825, 0xffff9800, 0xffe53935, 0xfffdd835, 0xff26a69a, 0xffab47bc
};
constexpr int colorCount = colors.size();

auto firstPassed(QList<MapMarkers::Marker> &markers)
{
    return std::find_if(markers.begin(), markers.end(), [](const auto &marker) { return marker.passed; });
}

void orderHistory(QList<MapMarkers::Marker> &markers)
{
    const auto history = std::stable_partition(markers.begin(), markers.end(),
                                                [](const auto &marker) { return !marker.passed; });
    std::stable_sort(history, markers.end(),
                     [](const auto &a, const auto &b) { return a.visitedAt > b.visitedAt; });
}
}

bool MapMarkers::Marker::operator==(const Marker &other) const
{
    return name == other.name && location == other.location && color == other.color && passed == other.passed
        && fromFavorite == other.fromFavorite && favoriteGroup == other.favoriteGroup
        && trackFile == other.trackFile && waypoint == other.waypoint
        && createdAt == other.createdAt && visitedAt == other.visitedAt && favoriteId == other.favoriteId
        && id == other.id;
}

MapMarkers::MapMarkers(const QString &path, Favorites *favorites, Tracks *tracks, QObject *parent)
    : QAbstractListModel(parent), m_path(path), m_favorites(favorites), m_tracks(tracks)
{
    if (m_favorites) {
        connect(m_favorites, &Favorites::locationsChanged, this, [this] {
            if (!m_changingHistory && !m_refreshingLocalOperations) {
                auto groups = m_favoriteGroups;
                const auto changes = m_favorites->markerGroupChanges();
                for (int i = qMin(m_favoriteGroupRevision, int(changes.size())); i < changes.size(); ++i) {
                    const auto &change = changes.at(i);
                    const auto index = groups.indexOf(change.first);
                    if (index >= 0) {
                        if (change.second.isNull())
                            groups.removeAt(index);
                        else
                            groups[index] = change.second;
                    }
                }
                auto markers = synchronizedMarkers(groups, m_trackGroups);
                if (!save(markers, groups, m_trackGroups)) {
                    if (m_favoriteGroups != groups) {
                        m_favoriteGroups = groups;
                        emit favoriteGroupsChanged();
                    }
                    m_favoriteGroupRevision = changes.size();
                    apply(std::move(markers));
                }
            }
        });
    }
    if (m_tracks) {
        connect(m_tracks, &Tracks::visibilityChanged, this, [this] {
            if (m_refreshingLocalOperations)
                return;
            if (!m_trackGroups.isEmpty())
                apply(synchronizedMarkers(m_favoriteGroups, m_trackGroups));
            emit waypointTracksChanged();
        });
        connect(m_tracks, &Tracks::waypointsChanged, this, [this] {
            if (!m_changingHistory && !m_refreshingLocalOperations)
                apply(synchronizedMarkers(m_favoriteGroups, m_trackGroups));
        });
        connect(m_tracks, &Tracks::tracksRelocated, this, [this](const QMap<QString, QString> &paths) {
            if (m_refreshingLocalOperations)
                return;
            auto groups = m_trackGroups;
            for (auto path = paths.cbegin(); path != paths.cend(); ++path) {
                if (groups.contains(path.key()))
                    groups.insert(path.value(), groups.take(path.key()));
            }
            if (groups != m_trackGroups)
                save(synchronizedMarkers(m_favoriteGroups, groups, paths), m_favoriteGroups, groups);
            emit waypointTracksChanged();
        });
        connect(m_tracks, &Tracks::trackRemoved, this, [this](const QString &fileName) {
            if (m_refreshingLocalOperations)
                return;
            if (m_trackGroups.contains(fileName)) {
                auto groups = m_trackGroups;
                groups.remove(fileName);
                save(synchronizedMarkers(m_favoriteGroups, groups), m_favoriteGroups, groups);
            }
            emit waypointTracksChanged();
        });
    }

    if (!LinkedGpxArchive::recover(path) || !recoverHistoryChange()) {
        m_loadFailed = true;
        return;
    }
    QFile file(path);
    if (!file.exists())
        return;
    const auto document = file.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(file.readAll()) : QJsonDocument();
    const auto root = document.object();
    if (root.contains(QStringLiteral("archivedTracks")) && !root.value(QStringLiteral("archivedTracks")).isObject()) {
        m_loadFailed = true;
        fail(tr("Could not read saved map markers."));
        return;
    }
    m_archivedTracks = root.value(QStringLiteral("archivedTracks")).toObject();
    const auto entries = document.isArray() ? QJsonValue(document.array()) : root.value(QStringLiteral("markers"));
    if (entries.isArray()) {
        for (const auto &value : root.value(QStringLiteral("favoriteGroups")).toArray()) {
            if (value.isString() && !m_favoriteGroups.contains(value.toString()))
                m_favoriteGroups.append(value.toString());
        }
        if (m_favorites && m_favorites->error().isEmpty()) {
            const auto changes = m_favorites->markerGroupChanges();
            const auto revision = qBound(0, root.value(QStringLiteral("favoriteGroupRevision")).toInt(), int(changes.size()));
            for (int i = revision; i < changes.size(); ++i) {
                const auto &change = changes.at(i);
                const auto index = m_favoriteGroups.indexOf(change.first);
                if (index >= 0) {
                    if (change.second.isNull())
                        m_favoriteGroups.removeAt(index);
                    else
                        m_favoriteGroups[index] = change.second;
                }
            }
            m_favoriteGroupRevision = changes.size();
        }
        const auto trackGroups = root.value(QStringLiteral("trackGroups")).toObject();
        for (auto group = trackGroups.begin(); group != trackGroups.end(); ++group) {
            QStringList categories;
            for (const auto &category : group.value().toArray()) {
                if (category.isString() && !categories.contains(category.toString()))
                    categories.append(category.toString());
            }
            if (!categories.isEmpty())
                m_trackGroups.insert(group.key(), categories);
        }
        for (const auto &value : entries.toArray()) {
            const auto entry = value.toObject();
            const QGeoCoordinate location(entry.value(QStringLiteral("latitude")).toDouble(91),
                                          entry.value(QStringLiteral("longitude")).toDouble(181));
            const int color = entry.value(QStringLiteral("color")).toInt(-1);
            if (!location.isValid() || color < 0 || color >= colorCount) {
                m_markers.clear();
                break;
            }
            m_markers.append({entry.value(QStringLiteral("name")).toString(),
                              {location.longitude(), location.latitude()}, color,
                               entry.value(QStringLiteral("passed")).toBool(),
                               entry.value(QStringLiteral("favoriteGroup")).isString(),
                                entry.value(QStringLiteral("favoriteGroup")).toString(),
                                entry.value(QStringLiteral("trackFile")).toString(),
                                entry.value(QStringLiteral("waypoint")).toInt(-1),
                                entry.value(QStringLiteral("createdAt")).toInteger(),
                                 entry.value(QStringLiteral("visitedAt")).toInteger(),
                                 entry.value(QStringLiteral("favoriteId")).toString(),
                                 entry.value(QStringLiteral("id")).toString()});
            if (m_markers.last().id.isEmpty())
                m_markers.last().id = QUuid::createUuid().toString(QUuid::WithoutBraces);
        }
        if (m_markers.size() == entries.toArray().size()) {
            if (m_favorites && m_favorites->error().isEmpty()) {
                if (!m_favoriteGroups.isEmpty()) {
                    QScopedValueRollback changing(m_changingHistory, true);
                    if (!m_favorites->ensureMarkerIds())
                        fail(tr("Could not identify linked favorites."));
                }
            }
            m_markers = synchronizedMarkers(m_favoriteGroups, m_trackGroups);
            const auto undo = root.value(QStringLiteral("historyUndo")).toObject();
            m_lastHistoryPosition = qMax(0, undo.value(QStringLiteral("position")).toInt());
            for (const auto &value : undo.value(QStringLiteral("ids")).toArray()) {
                const auto saved = value.toObject();
                const auto id = value.isString() ? value.toString() : saved.value(QStringLiteral("id")).toString();
                const auto it = std::find_if(m_markers.cbegin(), m_markers.cend(), [&](const auto &marker) {
                    return marker.id == id && marker.passed
                        && (value.isString() || marker.visitedAt == saved.value(QStringLiteral("visitedAt")).toInteger());
                });
                if (it != m_markers.cend())
                    m_lastHistoryMove.append(*it);
            }
            return;
        }
    }
    m_favoriteGroups.clear();
    m_trackGroups.clear();
    m_loadFailed = true;
    fail(tr("Could not read saved map markers."));
}

int MapMarkers::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : m_markers.size();
}

QVariant MapMarkers::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= m_markers.size())
        return {};
    const auto &marker = m_markers.at(index.row());
    switch (role) {
    case Name: return marker.name;
    case Location: return marker.location;
    case Color: return color(marker.color);
    case Passed: return marker.passed;
    case FromFavorite: return marker.fromFavorite;
    case FavoriteGroup: return marker.favoriteGroup;
    case TrackFile: return marker.trackFile;
    case TrackGroup: return QFileInfo(marker.trackFile).completeBaseName();
    case CreatedAt: return marker.createdAt;
    default: return {};
    }
}

QHash<int, QByteArray> MapMarkers::roleNames() const
{
    return {{Name, "markerName"}, {Location, "markerLocation"}, {Color, "markerColor"}, {Passed, "markerPassed"},
            {FromFavorite, "fromFavorite"}, {FavoriteGroup, "favoriteGroup"}, {TrackFile, "trackFile"},
            {TrackGroup, "trackGroup"}, {CreatedAt, "markerCreatedAt"}};
}

QString MapMarkers::error() const
{
    return m_error;
}

QStringList MapMarkers::favoriteGroups() const
{
    return m_favoriteGroups;
}

QStringList MapMarkers::waypointTracks() const
{
    QStringList files;
    if (m_tracks) {
        for (int row = 0; row < m_tracks->rowCount(); ++row) {
            if (!m_tracks->waypoints(row).isEmpty())
                files.append(m_tracks->fileName(row));
        }
    }
    return files;
}

QStringList MapMarkers::waypointCategories(const QString &fileName) const
{
    QStringList categories;
    if (m_tracks) {
        const auto points = m_tracks->waypoints(m_tracks->rowForFile(fileName));
        for (const auto &point : points) {
            if (!categories.contains(point.category))
                categories.append(point.category);
        }
    }
    return categories;
}

QStringList MapMarkers::selectedWaypointCategories(const QString &fileName) const
{
    return m_trackGroups.value(fileName);
}

bool MapMarkers::setWaypointCategories(const QString &fileName, const QStringList &categories)
{
    const auto available = waypointCategories(fileName);
    if (available.isEmpty())
        return fail(tr("The GPX file contains no waypoints."));
    QStringList selected;
    for (const auto &category : available) {
        if (categories.contains(category))
            selected.append(category);
    }
    if (selected.size() != categories.size())
        return fail(tr("The waypoint categories have changed."));
    auto groups = m_trackGroups;
    if (selected.isEmpty())
        groups.remove(fileName);
    else
        groups.insert(fileName, selected);
    if (!save(synchronizedMarkers(m_favoriteGroups, groups), m_favoriteGroups, groups))
        return false;
    if (!selected.isEmpty())
        m_tracks->setShown(m_tracks->rowForFile(fileName), true);
    return true;
}

QList<MapMarkers::Marker> MapMarkers::activeMarkers() const
{
    const auto end = std::find_if(m_markers.cbegin(), m_markers.cend(), [](const auto &marker) { return marker.passed; });
    return {m_markers.cbegin(), end};
}

bool MapMarkers::hasActive() const
{
    return !m_markers.isEmpty() && !m_markers.constFirst().passed;
}

QGeoCoordinate MapMarkers::firstActiveLocation() const
{
    if (!hasActive())
        return {};
    const auto &point = m_markers.constFirst().location;
    return {point.y(), point.x()};
}

QVariantList MapMarkers::sideMarkers() const
{
    QVariantList result;
    const auto markers = activeMarkers();
    for (int i = 0; i < qMin(2, int(markers.size())); ++i) {
        const auto &marker = markers.at(i);
        result.append(QVariantMap{{QStringLiteral("name"), marker.name},
                                  {QStringLiteral("location"), marker.location},
                                  {QStringLiteral("color"), color(marker.color)}});
    }
    return result;
}

QString MapMarkers::sideMarkerDistance(int index, const QPointF &origin, int unit) const
{
    const auto markers = activeMarkers();
    const QGeoCoordinate from(origin.y(), origin.x());
    if (index < 0 || index >= qMin(2, int(markers.size())) || !from.isValid()
        || unit < UnitFormatter::KilometersMeters || unit > UnitFormatter::NauticalFeet)
        return {};
    const auto point = markers.at(index).location;
    return UnitFormatter::distance(from.distanceTo(QGeoCoordinate(point.y(), point.x())),
                                   static_cast<UnitFormatter::DistanceUnit>(unit));
}

QVariantList MapMarkers::activeRouteChoices() const
{
    QVariantList choices;
    for (const auto &marker : m_markers) {
        if (marker.passed)
            break;
        choices.append(QVariantMap{{QStringLiteral("name"), marker.name},
                                   {QStringLiteral("location"), marker.location}});
    }
    return choices;
}

QList<QPointF> MapMarkers::selectedActiveLocations(const QList<int> &rows) const
{
    if (std::any_of(rows.cbegin(), rows.cend(), [this](int row) {
        return row < 0 || row >= m_markers.size() || m_markers.at(row).passed;
    })) {
        return {};
    }
    QList<QPointF> locations;
    for (int row = 0; row < m_markers.size(); ++row) {
        if (rows.contains(row))
            locations.append(m_markers.at(row).location);
    }
    return locations;
}

int MapMarkers::saveAsTrack(const QString &name)
{
    if (!m_tracks || !hasActive())
        return -1;

    OsmAnd::GpxDocument document;
    for (const auto &marker : activeMarkers()) {
        auto point = std::make_shared<OsmAnd::GpxDocument::WptPt>();
        point->position = {marker.location.y(), marker.location.x()};
        point->name = marker.name;
        if (marker.createdAt)
            point->timestamp = QDateTime::fromMSecsSinceEpoch(marker.createdAt, QTimeZone::UTC);
        auto extension = std::make_shared<OsmAnd::GpxExtensions::GpxExtension>();
        extension->name = QStringLiteral("color");
        extension->value = color(marker.color).name();
        point->addExtension(extension);
        document.points.append(std::move(point));
    }
    return m_tracks->saveWaypoints(document, name);
}

QColor MapMarkers::color(int index)
{
    return QColor::fromRgb(colors.at(index));
}

QString MapMarkers::sideMarkerEta(int index, const QPointF &origin, double speed, qint64 now) const
{
    const auto markers = activeMarkers();
    const QGeoCoordinate from(origin.y(), origin.x());
    if (index < 0 || index >= markers.size() || index > 1 || !from.isValid()
        || !std::isfinite(speed) || speed <= 0)
        return {};
    const auto point = markers.at(index).location;
    const int distance = int(from.distanceTo(QGeoCoordinate(point.y(), point.x())));
    const auto seconds = qint64(distance / speed);
    return QLocale().toString(QDateTime::fromMSecsSinceEpoch(now + seconds * 1000).time(), QLocale::ShortFormat);
}

bool MapMarkers::add(const QString &name, const QPointF &location)
{
    if (!QGeoCoordinate(location.y(), location.x()).isValid())
        return fail(tr("Invalid marker location."));
    auto markers = m_markers;
    const int color = markers.isEmpty() || markers.constFirst().passed ? 0 : (markers.constFirst().color + 1) % colorCount;
    markers.prepend({name.trimmed(), location, color, false, false, {}, {}, -1,
                     QDateTime::currentMSecsSinceEpoch()});
    markers.first().id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    return save(std::move(markers));
}

bool MapMarkers::setPassed(int row, bool passed)
{
    if (row < 0 || row >= m_markers.size() || m_markers.at(row).passed == passed)
        return false;
    const auto current = m_markers.at(row);
    if (passed) {
        const auto visitedAt = QDateTime::currentMSecsSinceEpoch();
        auto markers = m_markers;
        auto marker = markers.takeAt(row);
        marker.passed = true;
        marker.visitedAt = visitedAt;
        markers.insert(firstPassed(markers), marker);
        orderHistory(markers);
        const auto previous = m_lastHistoryMove;
        const auto previousPosition = m_lastHistoryPosition;
        m_lastHistoryMove = {marker};
        m_lastHistoryPosition = row;
        if (!saveHistoryChange(std::move(markers), {current}, visitedAt)) {
            m_lastHistoryMove = previous;
            m_lastHistoryPosition = previousPosition;
            return false;
        }
        emit historyMoveChanged();
        return true;
    }
    auto markers = m_markers;
    auto marker = markers.takeAt(row);
    marker.passed = false;
    marker.visitedAt = 0;
    markers.prepend(std::move(marker));
    orderHistory(markers);
    return saveHistoryChange(std::move(markers), {current}, 0);
}

bool MapMarkers::setLinkedVisitedAt(const Marker &marker, qint64 visitedAt)
{
    if (marker.fromFavorite)
        return m_favorites && (marker.favoriteId.isEmpty()
            ? m_favorites->setMarkerVisitedAt(marker.favoriteGroup, marker.name, marker.location, visitedAt)
            : m_favorites->setMarkerVisitedAtById(marker.favoriteId, visitedAt));
    return m_tracks && m_tracks->setWaypointVisitedAt(
        m_tracks->rowForFile(marker.trackFile), marker.waypoint, visitedAt);
}

bool MapMarkers::canUndoMoveToHistory() const
{
    return !m_lastHistoryMove.isEmpty();
}

bool MapMarkers::moveActiveToHistory()
{
    auto active = activeMarkers();
    if (active.isEmpty())
        return false;
    const auto originalActive = active;
    const auto visitedAt = QDateTime::currentMSecsSinceEpoch();
    auto markers = m_markers;
    for (auto it = markers.begin(), end = firstPassed(markers); it != end; ++it) {
        it->passed = true;
        it->visitedAt = visitedAt;
    }
    orderHistory(markers);
    const auto previous = m_lastHistoryMove;
    const auto previousPosition = m_lastHistoryPosition;
    for (auto &marker : active) {
        marker.passed = true;
        marker.visitedAt = visitedAt;
    }
    m_lastHistoryMove = std::move(active);
    m_lastHistoryPosition = 0;
    if (!saveHistoryChange(std::move(markers), originalActive, visitedAt)) {
        m_lastHistoryMove = previous;
        m_lastHistoryPosition = previousPosition;
        return false;
    }
    emit historyMoveChanged();
    return true;
}

bool MapMarkers::undoMoveToHistory()
{
    if (!canUndoMoveToHistory())
        return false;
    auto markers = m_markers;
    QList<Marker> changed;
    QList<Marker> restored;
    for (const auto &saved : std::as_const(m_lastHistoryMove)) {
        const auto it = std::find_if(markers.cbegin(), markers.cend(), [&](const auto &marker) {
            return marker.id == saved.id && marker.passed && marker.visitedAt == saved.visitedAt;
        });
        if (it == markers.cend())
            continue;
        const auto row = it - markers.cbegin();
        auto marker = markers.takeAt(row);
        changed.append(marker);
        marker.passed = false;
        marker.visitedAt = 0;
        restored.append(std::move(marker));
    }
    if (!changed.isEmpty()) {
        const int position = qMin(m_lastHistoryPosition, int(firstPassed(markers) - markers.begin()));
        for (int i = 0; i < restored.size(); ++i)
            markers.insert(position + i, restored.at(i));
        const auto previous = m_lastHistoryMove;
        m_lastHistoryMove.clear();
        if (!saveHistoryChange(std::move(markers), changed, 0)) {
            m_lastHistoryMove = previous;
            return false;
        }
        apply(synchronizedMarkers(m_favoriteGroups, m_trackGroups));
    }
    if (!m_lastHistoryMove.isEmpty()) {
        const auto previous = m_lastHistoryMove;
        m_lastHistoryMove.clear();
        if (!save(m_markers)) {
            m_lastHistoryMove = previous;
            return false;
        }
    }
    emit historyMoveChanged();
    return true;
}

bool MapMarkers::saveHistoryChange(QList<Marker> markers, const QList<Marker> &changed, qint64 visitedAt)
{
    if (m_loadFailed || m_changingHistory || QFileInfo::exists(m_path + QStringLiteral(".gpx-journal")))
        return false;
    // The marker store is the commit point. Until it contains this journal's
    // transaction ID, recovery restores the linked sources to their old state.
    QScopedValueRollback changing(m_changingHistory, true);
    QJsonArray entries;
    for (const auto &marker : changed) {
        if (!marker.fromFavorite && marker.trackFile.isEmpty())
            continue;
        entries.append(QJsonObject{{QStringLiteral("favorite"), marker.fromFavorite},
                                   {QStringLiteral("favoriteId"), marker.favoriteId},
                                   {QStringLiteral("group"), marker.favoriteGroup},
                                   {QStringLiteral("name"), marker.name},
                                   {QStringLiteral("longitude"), marker.location.x()},
                                   {QStringLiteral("latitude"), marker.location.y()},
                                   {QStringLiteral("track"), marker.trackFile},
                                   {QStringLiteral("waypoint"), marker.waypoint},
                                   {QStringLiteral("before"), marker.visitedAt},
                                   {QStringLiteral("after"), visitedAt}});
    }
    if (!entries.isEmpty()) {
        if (!QDir().mkpath(QFileInfo(m_path).absolutePath()))
            return fail(tr("Could not create the map markers directory."));
        const auto transaction = QUuid::createUuid().toString(QUuid::WithoutBraces);
        const auto data = QJsonDocument(QJsonObject{{QStringLiteral("version"), 1},
            {QStringLiteral("transaction"), transaction}, {QStringLiteral("entries"), entries}}).toJson();
        QSaveFile journal(m_path + QStringLiteral(".history-journal"));
        if (!journal.open(QIODevice::WriteOnly) || journal.write(data) != data.size() || !journal.commit())
            return fail(tr("Could not save the marker history journal."));
        m_historyTransaction = transaction;
    }
    QList<Marker> written;
    bool linkedWriteFailed = false;
    for (const auto &marker : changed) {
        if (!marker.fromFavorite && marker.trackFile.isEmpty())
            continue;
        if (!setLinkedVisitedAt(marker, visitedAt)) {
            linkedWriteFailed = true;
            break;
        }
        written.append(marker);
    }
    if (!linkedWriteFailed && save(std::move(markers))) {
        if (!m_historyTransaction.isEmpty() && !QFile::remove(m_path + QStringLiteral(".history-journal"))) {
            m_loadFailed = true;
            fail(tr("Could not remove the marker history journal. Restart to recover."));
            return true;
        }
        m_historyTransaction.clear();
        return true;
    }

    bool rollbackFailed = false;
    for (auto it = written.crbegin(); it != written.crend(); ++it) {
        if (!setLinkedVisitedAt(*it, it->visitedAt))
            rollbackFailed = true;
    }
    if (rollbackFailed) {
        m_loadFailed = true;
        apply(synchronizedMarkers(m_favoriteGroups, m_trackGroups));
        return fail(tr("Could not restore all linked waypoints after the history change failed."));
    }
    if (!m_historyTransaction.isEmpty() && !QFile::remove(m_path + QStringLiteral(".history-journal"))) {
        m_loadFailed = true;
        return fail(tr("Could not remove the marker history journal. Restart to recover."));
    }
    m_historyTransaction.clear();
    return linkedWriteFailed ? fail(tr("Could not update a linked waypoint.")) : false;
}

bool MapMarkers::recoverHistoryChange()
{
    QFile journal(m_path + QStringLiteral(".history-journal"));
    if (!journal.exists())
        return true;
    if (!journal.open(QIODevice::ReadOnly))
        return fail(tr("Could not read the marker history journal."));
    QJsonParseError error;
    const auto doc = QJsonDocument::fromJson(journal.readAll(), &error);
    const auto root = doc.object();
    const auto transaction = root.value(QStringLiteral("transaction")).toString();
    const auto entries = root.value(QStringLiteral("entries"));
    if (error.error != QJsonParseError::NoError || root.value(QStringLiteral("version")).toInt() != 1
        || transaction.isEmpty() || !entries.isArray() || entries.toArray().isEmpty())
        return fail(tr("The marker history journal is invalid."));
    QFile store(m_path);
    QString committed;
    if (!store.exists())
        return fail(tr("Could not read saved map markers for recovery."));
    {
        if (!store.open(QIODevice::ReadOnly))
            return fail(tr("Could not read saved map markers for recovery."));
        QJsonParseError storeError;
        const auto storeDoc = QJsonDocument::fromJson(store.readAll(), &storeError);
        if (storeError.error != QJsonParseError::NoError || (!storeDoc.isObject() && !storeDoc.isArray()))
            return fail(tr("Could not read saved map markers for recovery."));
        committed = storeDoc.object().value(QStringLiteral("historyTransaction")).toString();
    }
    QScopedValueRollback changing(m_changingHistory, true);
    QList<QPair<Marker, qint64>> writes;
    for (const auto &value : entries.toArray()) {
        if (!value.isObject())
            return fail(tr("The marker history journal is invalid."));
        const auto entry = value.toObject();
        if (!entry.value(QStringLiteral("favorite")).isBool()
            || !entry.value(QStringLiteral("before")).isDouble()
            || !entry.value(QStringLiteral("after")).isDouble()
            || !entry.value(QStringLiteral("longitude")).isDouble()
            || !entry.value(QStringLiteral("latitude")).isDouble()
            || !entry.value(QStringLiteral("name")).isString()
            || !entry.value(QStringLiteral("track")).isString()
            || !entry.value(QStringLiteral("group")).isString()
            || !entry.value(QStringLiteral("favoriteId")).isString())
            return fail(tr("The marker history journal is invalid."));
        Marker marker;
        marker.fromFavorite = entry.value(QStringLiteral("favorite")).toBool();
        marker.favoriteId = entry.value(QStringLiteral("favoriteId")).toString();
        marker.favoriteGroup = entry.value(QStringLiteral("group")).toString();
        marker.trackFile = entry.value(QStringLiteral("track")).toString();
        marker.waypoint = entry.value(QStringLiteral("waypoint")).toInt(-1);
        marker.name = entry.value(QStringLiteral("name")).toString();
        marker.location = {entry.value(QStringLiteral("longitude")).toDouble(),
                           entry.value(QStringLiteral("latitude")).toDouble()};
        const auto before = entry.value(QStringLiteral("before")).toInteger();
        const auto after = entry.value(QStringLiteral("after")).toInteger();
        if (!QGeoCoordinate(marker.location.y(), marker.location.x()).isValid()
            || (!marker.fromFavorite && (marker.trackFile.isEmpty() || marker.waypoint < 0))
            || (marker.fromFavorite && !marker.trackFile.isEmpty()))
            return fail(tr("The marker history journal is invalid."));
        qint64 current = -1;
        if (marker.fromFavorite && m_favorites) {
            for (const auto &point : m_favorites->markerPoints(marker.favoriteGroup)) {
                if ((!marker.favoriteId.isEmpty() && point.id == marker.favoriteId)
                    || (marker.favoriteId.isEmpty() && point.name == marker.name && point.location == marker.location)) {
                    current = point.visitedAt;
                    break;
                }
            }
        } else if (!marker.trackFile.isEmpty() && m_tracks) {
            for (const auto &point : m_tracks->waypoints(m_tracks->rowForFile(marker.trackFile))) {
                constexpr double tolerance = 0.00000005 + 1e-12;
                if (point.index == marker.waypoint && point.name == marker.name
                    && std::abs(point.location.x() - marker.location.x()) <= tolerance
                    && std::abs(point.location.y() - marker.location.y()) <= tolerance) {
                    current = point.visitedAt;
                    break;
                }
            }
        }
        const auto target = committed == transaction ? after : before;
        if (current != before && current != after)
            return fail(tr("Could not recover a linked marker history change."));
        if (current != target)
            writes.append({marker, target});
    }
    for (const auto &write : std::as_const(writes)) {
        if (!setLinkedVisitedAt(write.first, write.second))
            return fail(tr("Could not recover a linked marker history change."));
    }
    journal.close();
    if (!journal.remove())
        return fail(tr("Could not remove the marker history journal."));
    return true;
}

bool MapMarkers::moveToTop(int row)
{
    if (row <= 0 || row >= m_markers.size() || m_markers.at(row).passed)
        return false;
    auto markers = m_markers;
    markers.move(row, 0);
    return save(std::move(markers));
}

bool MapMarkers::sortActive(Order order, const QPointF &reference)
{
    auto markers = m_markers;
    const QGeoCoordinate origin(reference.y(), reference.x());
    if (order < ByName || order > OldestFirst)
        return false;
    const auto distance = [&origin](const Marker &marker) {
        return int(origin.distanceTo(QGeoCoordinate(marker.location.y(), marker.location.x())));
    };
    std::stable_sort(markers.begin(), firstPassed(markers), [&](const Marker &a, const Marker &b) {
        switch (order) {
        case FarthestFirst:
        case NearestFirst:
            if (origin.isValid())
                return order == FarthestFirst ? distance(a) > distance(b) : distance(a) < distance(b);
            [[fallthrough]];
        case ByName:
            return a.name.compare(b.name, Qt::CaseInsensitive) < 0;
        case NewestFirst:
            return a.createdAt > b.createdAt;
        case OldestFirst:
            return a.createdAt < b.createdAt;
        }
        return false;
    });
    return save(std::move(markers));
}

bool MapMarkers::remove(int row)
{
    if (row < 0 || row >= m_markers.size() || m_markers.at(row).fromFavorite
        || !m_markers.at(row).trackFile.isEmpty())
        return false;
    auto markers = m_markers;
    markers.removeAt(row);
    return save(std::move(markers));
}

bool MapMarkers::clearStandaloneHistory()
{
    auto markers = m_markers;
    const auto end = std::remove_if(markers.begin(), markers.end(), [](const Marker &marker) {
        return marker.passed && !marker.fromFavorite && marker.trackFile.isEmpty();
    });
    if (end == markers.end())
        return false;
    markers.erase(end, markers.end());
    return save(std::move(markers));
}

bool MapMarkers::setFavoriteGroupEnabled(const QString &group, bool enabled)
{
    if (!m_favorites || !m_favorites->groups().contains(group))
        return fail(tr("The favorites group no longer exists."));
    if (enabled && !m_favorites->ensureMarkerIds())
        return fail(tr("Could not identify linked favorites."));
    auto groups = m_favoriteGroups;
    if (groups.contains(group) == enabled)
        return true;
    if (enabled)
        groups.append(group);
    else
        groups.removeAll(group);
    return save(synchronizedMarkers(groups, m_trackGroups), groups, m_trackGroups);
}

QList<MapMarkers::Marker> MapMarkers::synchronizedMarkers(const QStringList &groups,
                                                         const TrackGroups &trackGroups,
                                                         const QMap<QString, QString> &relocated,
                                                         const QMap<QString, QString> &renamedGroups) const
{
    QList<Marker> linked;
    const auto existingGroups = m_favorites ? m_favorites->groups() : QStringList{};
    int nextColor = m_markers.isEmpty() || m_markers.first().passed ? 0 : (m_markers.first().color + 1) % colorCount;
    for (const auto &group : groups) {
        if (!existingGroups.contains(group))
            continue;
        const bool visible = m_favorites->groupVisible(group);
        for (const auto &point : m_favorites->markerPoints(group)) {
            if (!visible && !point.passed)
                continue;
            linked.append({point.name, point.location, nextColor, point.passed, true, group, {}, -1,
                           point.createdAt, point.visitedAt, point.id});
            nextColor = (nextColor + 1) % colorCount;
        }
    }
    if (m_tracks) {
        for (auto group = trackGroups.cbegin(); group != trackGroups.cend(); ++group) {
            const auto row = m_tracks->rowForFile(group.key());
            const bool shown = m_tracks->isShown(row);
            for (const auto &point : m_tracks->waypoints(row)) {
                if (!group.value().contains(point.category) || (!shown && !point.passed))
                    continue;
                linked.append({point.name, point.location, nextColor, point.passed, false, {}, group.key(),
                               point.index, point.createdAt, point.visitedAt});
                nextColor = (nextColor + 1) % colorCount;
            }
        }
    }

    QList<Marker> result;
    for (const auto &marker : m_markers) {
        if ((!marker.fromFavorite && marker.trackFile.isEmpty())
            || (marker.fromFavorite && !m_favorites) || (!marker.trackFile.isEmpty() && !m_tracks)) {
            result.append(marker);
            continue;
        }
        const auto trackFile = relocated.value(marker.trackFile, marker.trackFile);
        const auto favoriteGroup = renamedGroups.value(marker.favoriteGroup, marker.favoriteGroup);
        auto match = std::find_if(linked.begin(), linked.end(), [&](const auto &candidate) {
            if (marker.fromFavorite && !marker.favoriteId.isEmpty())
                return candidate.fromFavorite && candidate.favoriteId == marker.favoriteId;
            // Saving a waypoint visit rounds GPX coordinates to seven decimal places.
            constexpr double gpxTolerance = 0.00000005 + 1e-12;
            const bool sameLocation = trackFile.isEmpty() ? candidate.location == marker.location
                : std::abs(candidate.location.x() - marker.location.x()) <= gpxTolerance
                    && std::abs(candidate.location.y() - marker.location.y()) <= gpxTolerance;
            return candidate.fromFavorite == marker.fromFavorite && candidate.favoriteGroup == favoriteGroup
                && candidate.trackFile == trackFile && candidate.waypoint == marker.waypoint
                && candidate.name == marker.name && sameLocation;
        });
        if (match == linked.end())
            continue;
        match->color = marker.color;
        match->id = marker.id;
        result.append(*match);
        linked.erase(match);
    }
    for (auto &marker : linked)
        marker.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    result.append(linked);
    orderHistory(result);
    return result;
}

bool MapMarkers::save(QList<Marker> markers)
{
    return save(std::move(markers), m_favoriteGroups, m_trackGroups);
}

bool MapMarkers::save(QList<Marker> markers, const QStringList &groups, const TrackGroups &trackGroups)
{
    if (m_loadFailed || QFileInfo::exists(m_path + QStringLiteral(".gpx-journal")))
        return false;
    if (!QDir().mkpath(QFileInfo(m_path).absolutePath()))
        return fail(tr("Could not create the map markers directory."));

    QJsonArray entries;
    for (const auto &marker : std::as_const(markers)) {
        QJsonObject entry{
            {QStringLiteral("name"), marker.name},
            {QStringLiteral("latitude"), marker.location.y()},
            {QStringLiteral("longitude"), marker.location.x()},
            {QStringLiteral("color"), marker.color},
            {QStringLiteral("passed"), marker.passed},
            {QStringLiteral("createdAt"), marker.createdAt},
            {QStringLiteral("visitedAt"), marker.visitedAt}
        };
        entry.insert(QStringLiteral("id"), marker.id);
        if (marker.fromFavorite)
            entry.insert(QStringLiteral("favoriteGroup"), marker.favoriteGroup);
        if (!marker.favoriteId.isEmpty())
            entry.insert(QStringLiteral("favoriteId"), marker.favoriteId);
        if (!marker.trackFile.isEmpty()) {
            entry.insert(QStringLiteral("trackFile"), marker.trackFile);
            entry.insert(QStringLiteral("waypoint"), marker.waypoint);
        }
        entries.append(entry);
    }
    QJsonObject tracks;
    for (auto group = trackGroups.cbegin(); group != trackGroups.cend(); ++group)
        tracks.insert(group.key(), QJsonArray::fromStringList(group.value()));
    QJsonArray undoIds;
    for (const auto &marker : std::as_const(m_lastHistoryMove))
        undoIds.append(QJsonObject{{QStringLiteral("id"), marker.id},
                                   {QStringLiteral("visitedAt"), marker.visitedAt}});
    const auto data = QJsonDocument(QJsonObject{{QStringLiteral("markers"), entries},
        {QStringLiteral("favoriteGroups"), QJsonArray::fromStringList(groups)},
        {QStringLiteral("favoriteGroupRevision"), m_favorites ? int(m_favorites->markerGroupChanges().size()) : m_favoriteGroupRevision},
        {QStringLiteral("trackGroups"), tracks},
        {QStringLiteral("archivedTracks"), m_archivedTracks},
        {QStringLiteral("historyTransaction"), m_historyTransaction},
        {QStringLiteral("historyUndo"), QJsonObject{{QStringLiteral("position"), m_lastHistoryPosition},
                                                     {QStringLiteral("ids"), undoIds}}}}).toJson();
    QSaveFile file(m_path);
    if (!file.open(QIODevice::WriteOnly) || file.write(data) != data.size() || !file.commit())
        return fail(tr("Could not save map markers: %1").arg(file.errorString()));

    if (m_favoriteGroups != groups) {
        m_favoriteGroups = groups;
        emit favoriteGroupsChanged();
    }
    m_trackGroups = trackGroups;
    if (m_favorites)
        m_favoriteGroupRevision = m_favorites->markerGroupChanges().size();
    apply(std::move(markers));
    if (!m_error.isEmpty()) {
        m_error.clear();
        emit errorChanged();
    }
    return true;
}

void MapMarkers::reloadAfterGpxMove()
{
    MapMarkers reloaded(m_path, m_favorites, m_tracks);
    if (reloaded.m_loadFailed) {
        m_refreshingLocalOperations = false;
        m_loadFailed = true;
        fail(tr("Could not read saved map markers."));
        return;
    }
    const bool groupsChanged = m_favoriteGroups != reloaded.m_favoriteGroups;
    m_favoriteGroups = reloaded.m_favoriteGroups;
    m_trackGroups = reloaded.m_trackGroups;
    m_archivedTracks = reloaded.m_archivedTracks;
    m_favoriteGroupRevision = reloaded.m_favoriteGroupRevision;
    m_lastHistoryMove = reloaded.m_lastHistoryMove;
    m_lastHistoryPosition = reloaded.m_lastHistoryPosition;
    m_loadFailed = false;
    m_refreshingLocalOperations = false;
    apply(reloaded.m_markers);
    if (groupsChanged)
        emit favoriteGroupsChanged();
    emit waypointTracksChanged();
    emit historyMoveChanged();
}

void MapMarkers::beginLocalOperationsRefresh()
{
    m_refreshingLocalOperations = true;
}

void MapMarkers::apply(QList<Marker> markers)
{
    if (m_markers == markers)
        return;
    const bool hadActive = hasActive();
    const auto previousLocation = firstActiveLocation();
    beginResetModel();
    m_markers = std::move(markers);
    endResetModel();
    emit sideMarkersChanged();
    if (hasActive() != hadActive)
        emit hasActiveChanged();
    if (firstActiveLocation() != previousLocation)
        emit firstActiveLocationChanged();
}

bool MapMarkers::fail(const QString &message)
{
    if (m_error != message) {
        m_error = message;
        emit errorChanged();
    }
    return false;
}
