#include <OsmAndCore/QtExtensions.h>
#include "MapMarkers.h"
#include "FavoriteGroupJournal.h"
#include "MarkerHistoryTransaction.h"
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
        && id == other.id && poiOrigin == other.poiOrigin;
}

MapMarkers::MapMarkers(const QString &path, Favorites *favorites, Tracks *tracks, QObject *parent)
    : QAbstractListModel(parent), m_path(path), m_favorites(favorites), m_tracks(tracks), m_history(std::make_unique<MarkerHistoryTransaction>(*this))
{
    if (m_favorites) {
        connect(m_favorites, &Favorites::locationsChanged, this, [this] {
            if (!m_history->changing() && !m_refreshingLocalOperations) {
                const auto changes = m_favorites->markerGroupChanges();
                auto replay = FavoriteGroupJournal::replay(m_favoriteGroups, changes, m_favoriteGroupRevision);
                auto groups = std::move(replay.groups);
                auto markers = synchronizedMarkers(groups, m_trackGroups);
                if (!save(markers, groups, m_trackGroups)) {
                    if (m_favoriteGroups != groups) {
                        m_favoriteGroups = groups;
                        emit favoriteGroupsChanged();
                    }
                    m_favoriteGroupRevision = replay.revision;
                    apply(std::move(markers));
                }
            }
        });
    }
    if (m_tracks) {
        connect(m_tracks, &Tracks::visibilityChanged, this, [this] {
            if (m_refreshingLocalOperations)
                return;
            const QPointer<MapMarkers> alive(this);
            if (!m_trackGroups.isEmpty())
                apply(synchronizedMarkers(m_favoriteGroups, m_trackGroups));
            if (alive)
                emit waypointTracksChanged();
        });
        connect(m_tracks, &Tracks::waypointsChanged, this, [this] {
            if (!m_history->changing() && !m_refreshingLocalOperations)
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

    restoreMarkers();
}

void MapMarkers::restoreMarkers()
{
    if (!LinkedGpxArchive::recover(m_path) || !m_history->recover()) {
        m_loadFailed = true;
        return;
    }
    QFile file(m_path);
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
            auto replay = FavoriteGroupJournal::replay(
                std::move(m_favoriteGroups), changes,
                root.value(QStringLiteral("favoriteGroupRevision")).toInt());
            m_favoriteGroups = std::move(replay.groups);
            m_favoriteGroupRevision = replay.revision;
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
                                  entry.value(QStringLiteral("id")).toString(),
                                  entry.value(QStringLiteral("poiOrigin")).toString()});
            if (m_markers.last().id.isEmpty())
                m_markers.last().id = QUuid::createUuid().toString(QUuid::WithoutBraces);
        }
        if (m_markers.size() == entries.toArray().size()) {
            if (m_favorites && m_favorites->error().isEmpty()) {
                if (!m_favoriteGroups.isEmpty()) {
                    QScopedValueRollback changing(m_history->changingFlag(), true);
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

MapMarkers::~MapMarkers() = default;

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
    case Id: return marker.id;
    default: return {};
    }
}

QHash<int, QByteArray> MapMarkers::roleNames() const
{
    return {{Name, "markerName"}, {Location, "markerLocation"}, {Color, "markerColor"}, {Passed, "markerPassed"},
            {FromFavorite, "fromFavorite"}, {FavoriteGroup, "favoriteGroup"}, {TrackFile, "trackFile"},
            {TrackGroup, "trackGroup"}, {CreatedAt, "markerCreatedAt"}, {Id, "markerId"}};
}

int MapMarkers::markerState(const QString &id) const
{
    if (id.isEmpty())
        return -1;
    for (const auto &marker : m_markers)
        if (marker.id == id)
            return marker.passed ? 1 : 0;
    return -1;
}

bool MapMarkers::setPassedById(const QString &id, bool passed)
{
    if (id.isEmpty())
        return false;
    for (int row = 0; row < m_markers.size(); ++row)
        if (m_markers.at(row).id == id)
            return setPassed(row, passed);
    return false;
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

bool MapMarkers::setWaypointCategories(QString fileName, const QStringList &categories)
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
    const QPointer<Tracks> tracks(m_tracks);
    const auto identity = tracks ? tracks->entryIdentity(tracks->rowForFile(fileName)) : QString();
    auto groups = m_trackGroups;
    if (selected.isEmpty())
        groups.remove(fileName);
    else
        groups.insert(fileName, selected);
    quint64 revision = 0;
    const QPointer<MapMarkers> alive(this);
    if (!save(synchronizedMarkers(m_favoriteGroups, groups), m_favoriteGroups, groups, &fileName, &revision))
        return false;
    if (!selected.isEmpty() && alive && tracks && m_tracks == tracks
        && m_waypointRevisions.value(fileName) == revision) {
        const int row = tracks->rowForIdentity(identity);
        if (row >= 0 && row == tracks->rowForFile(fileName))
            tracks->setShown(row, true);
    }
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
    return addMarker(name, location, {});
}

bool MapMarkers::addPoi(const QString &name, const QPointF &location, const QString &origin)
{
    const auto parts = origin.split(QLatin1Char('/'));
    bool valid = false;
    const auto id = parts.size() == 2 ? parts.at(1).toLongLong(&valid) : 0;
    return addMarker(name, location, valid && id > 0 && QString::number(id) == parts.at(1)
        && (parts.at(0) == QLatin1String("node") || parts.at(0) == QLatin1String("way")) ? origin : QString());
}

bool MapMarkers::addMarker(const QString &name, const QPointF &location, const QString &poiOrigin)
{
    if (!QGeoCoordinate(location.y(), location.x()).isValid())
        return fail(tr("Invalid marker location."));
    auto markers = m_markers;
    const int color = markers.isEmpty() || markers.constFirst().passed ? 0 : (markers.constFirst().color + 1) % colorCount;
    markers.prepend({name.trimmed(), location, color, false, false, {}, {}, -1,
                     QDateTime::currentMSecsSinceEpoch()});
    markers.first().id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    markers.first().poiOrigin = poiOrigin;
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
        if (!m_history->save(std::move(markers), {current}, visitedAt)) {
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
    const auto previous = m_lastHistoryMove;
    m_lastHistoryMove.removeIf([&](const auto &saved) {
        return saved.id == current.id && saved.visitedAt == current.visitedAt;
    });
    if (!m_history->save(std::move(markers), {current}, 0)) {
        m_lastHistoryMove = previous;
        return false;
    }
    if (previous.size() != m_lastHistoryMove.size())
        emit historyMoveChanged();
    return true;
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
    if (!m_history->save(std::move(markers), originalActive, visitedAt)) {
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
        if (!m_history->save(std::move(markers), changed, 0)) {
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

bool MapMarkers::save(QList<Marker> markers, QStringList groups, TrackGroups trackGroups,
                      const QString *selectionFile, quint64 *selectionRevision)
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
        if (!marker.poiOrigin.isEmpty())
            entry.insert(QStringLiteral("poiOrigin"), marker.poiOrigin);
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
        {QStringLiteral("historyTransaction"), m_history->transaction()},
        {QStringLiteral("historyUndo"), QJsonObject{{QStringLiteral("position"), m_lastHistoryPosition},
                                                     {QStringLiteral("ids"), undoIds}}}}).toJson();
    QSaveFile file(m_path);
    if (!file.open(QIODevice::WriteOnly) || file.write(data) != data.size() || !file.commit())
        return fail(tr("Could not save map markers: %1").arg(file.errorString()));

    const QPointer<MapMarkers> alive(this);
    const auto commitRevision = ++m_commitRevision;
    const auto errorRevision = m_errorRevision;
    const auto previousTracks = m_trackGroups;
    for (auto it = previousTracks.cbegin(); it != previousTracks.cend(); ++it) {
        if (trackGroups.value(it.key()) != it.value())
            ++m_waypointRevisions[it.key()];
    }
    for (auto it = trackGroups.cbegin(); it != trackGroups.cend(); ++it) {
        if (!previousTracks.contains(it.key()))
            ++m_waypointRevisions[it.key()];
    }
    if (selectionFile) {
        *selectionRevision = ++m_waypointRevisions[*selectionFile];
    }
    m_trackGroups = trackGroups;
    if (m_favoriteGroups != groups) {
        m_favoriteGroups = groups;
        emit favoriteGroupsChanged();
        if (!alive || m_commitRevision != commitRevision)
            return true;
    }
    if (m_favorites)
        m_favoriteGroupRevision = m_favorites->markerGroupChanges().size();
    apply(std::move(markers));
    if (alive && m_commitRevision == commitRevision && m_errorRevision == errorRevision
        && !m_error.isEmpty()) {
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
    for (auto it = m_trackGroups.cbegin(); it != m_trackGroups.cend(); ++it)
        ++m_waypointRevisions[it.key()];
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
    const QPointer<MapMarkers> alive(this);
    beginResetModel();
    if (!alive)
        return;
    m_markers = std::move(markers);
    endResetModel();
    if (!alive)
        return;
    emit sideMarkersChanged();
    if (alive && hasActive() != hadActive)
        emit hasActiveChanged();
    if (alive && firstActiveLocation() != previousLocation)
        emit firstActiveLocationChanged();
}

bool MapMarkers::fail(const QString &message)
{
    ++m_errorRevision;
    if (m_error != message) {
        m_error = message;
        emit errorChanged();
    }
    return false;
}
