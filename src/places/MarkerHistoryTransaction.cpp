#include <OsmAndCore/QtExtensions.h>
#include "MarkerHistoryTransaction.h"
#include "Favorites.h"
#include "tracks/Tracks.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGeoCoordinate>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QScopedValueRollback>
#include <QUuid>
#include <cmath>
#include <utility>

using Marker = MapMarkers::Marker;

MarkerHistoryTransaction::MarkerHistoryTransaction(MapMarkers &owner) : m_owner(owner) {}

bool MarkerHistoryTransaction::setLinkedVisitedAt(const Marker &marker, qint64 visitedAt)
{
    if (marker.fromFavorite)
        return m_owner.m_favorites && (marker.favoriteId.isEmpty()
            ? m_owner.m_favorites->setMarkerVisitedAt(marker.favoriteGroup, marker.name, marker.location, visitedAt)
            : m_owner.m_favorites->setMarkerVisitedAtById(marker.favoriteId, visitedAt));
    return m_owner.m_tracks && m_owner.m_tracks->setWaypointVisitedAt(
        m_owner.m_tracks->rowForFile(marker.trackFile), marker.waypoint, visitedAt);
}

bool MarkerHistoryTransaction::save(QList<Marker> markers, const QList<Marker> &changed, qint64 visitedAt)
{
    if (m_owner.m_loadFailed || m_changingHistory || QFileInfo::exists(m_owner.m_path + QStringLiteral(".gpx-journal")))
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
        if (!QDir().mkpath(QFileInfo(m_owner.m_path).absolutePath()))
            return m_owner.fail(MapMarkers::tr("Could not create the map markers directory."));
        const auto transaction = QUuid::createUuid().toString(QUuid::WithoutBraces);
        const auto data = QJsonDocument(QJsonObject{{QStringLiteral("version"), 1},
            {QStringLiteral("transaction"), transaction}, {QStringLiteral("entries"), entries}}).toJson();
        QSaveFile journal(m_owner.m_path + QStringLiteral(".history-journal"));
        if (!journal.open(QIODevice::WriteOnly) || journal.write(data) != data.size() || !journal.commit())
            return m_owner.fail(MapMarkers::tr("Could not save the marker history journal."));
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
    if (!linkedWriteFailed && m_owner.save(std::move(markers))) {
        if (!m_historyTransaction.isEmpty() && !QFile::remove(m_owner.m_path + QStringLiteral(".history-journal"))) {
            m_owner.m_loadFailed = true;
            m_owner.fail(MapMarkers::tr("Could not remove the marker history journal. Restart to recover."));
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
        m_owner.m_loadFailed = true;
        m_owner.apply(m_owner.synchronizedMarkers(m_owner.m_favoriteGroups, m_owner.m_trackGroups));
        return m_owner.fail(MapMarkers::tr("Could not restore all linked waypoints after the history change failed."));
    }
    if (!m_historyTransaction.isEmpty() && !QFile::remove(m_owner.m_path + QStringLiteral(".history-journal"))) {
        m_owner.m_loadFailed = true;
        return m_owner.fail(MapMarkers::tr("Could not remove the marker history journal. Restart to recover."));
    }
    m_historyTransaction.clear();
    return linkedWriteFailed ? m_owner.fail(MapMarkers::tr("Could not update a linked waypoint.")) : false;
}

bool MarkerHistoryTransaction::recover()
{
    QFile journal(m_owner.m_path + QStringLiteral(".history-journal"));
    if (!journal.exists())
        return true;
    if (!journal.open(QIODevice::ReadOnly))
        return m_owner.fail(MapMarkers::tr("Could not read the marker history journal."));
    QJsonParseError error;
    const auto doc = QJsonDocument::fromJson(journal.readAll(), &error);
    const auto root = doc.object();
    const auto transaction = root.value(QStringLiteral("transaction")).toString();
    const auto entries = root.value(QStringLiteral("entries"));
    if (error.error != QJsonParseError::NoError || root.value(QStringLiteral("version")).toInt() != 1
        || transaction.isEmpty() || !entries.isArray() || entries.toArray().isEmpty())
        return m_owner.fail(MapMarkers::tr("The marker history journal is invalid."));
    QFile store(m_owner.m_path);
    QString committed;
    if (!store.exists())
        return m_owner.fail(MapMarkers::tr("Could not read saved map markers for recovery."));
    {
        if (!store.open(QIODevice::ReadOnly))
            return m_owner.fail(MapMarkers::tr("Could not read saved map markers for recovery."));
        QJsonParseError storeError;
        const auto storeDoc = QJsonDocument::fromJson(store.readAll(), &storeError);
        if (storeError.error != QJsonParseError::NoError || (!storeDoc.isObject() && !storeDoc.isArray()))
            return m_owner.fail(MapMarkers::tr("Could not read saved map markers for recovery."));
        committed = storeDoc.object().value(QStringLiteral("historyTransaction")).toString();
    }
    QScopedValueRollback changing(m_changingHistory, true);
    QList<QPair<Marker, qint64>> writes;
    for (const auto &value : entries.toArray()) {
        if (!value.isObject())
            return m_owner.fail(MapMarkers::tr("The marker history journal is invalid."));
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
            return m_owner.fail(MapMarkers::tr("The marker history journal is invalid."));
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
            return m_owner.fail(MapMarkers::tr("The marker history journal is invalid."));
        qint64 current = -1;
        if (marker.fromFavorite && m_owner.m_favorites) {
            for (const auto &point : m_owner.m_favorites->markerPoints(marker.favoriteGroup)) {
                if ((!marker.favoriteId.isEmpty() && point.id == marker.favoriteId)
                    || (marker.favoriteId.isEmpty() && point.name == marker.name && point.location == marker.location)) {
                    current = point.visitedAt;
                    break;
                }
            }
        } else if (!marker.trackFile.isEmpty() && m_owner.m_tracks) {
            for (const auto &point : m_owner.m_tracks->waypoints(m_owner.m_tracks->rowForFile(marker.trackFile))) {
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
            return m_owner.fail(MapMarkers::tr("Could not recover a linked marker history change."));
        if (current != target)
            writes.append({marker, target});
    }
    for (const auto &write : std::as_const(writes)) {
        if (!setLinkedVisitedAt(write.first, write.second))
            return m_owner.fail(MapMarkers::tr("Could not recover a linked marker history change."));
    }
    journal.close();
    if (!journal.remove())
        return m_owner.fail(MapMarkers::tr("Could not remove the marker history journal."));
    return true;
}
