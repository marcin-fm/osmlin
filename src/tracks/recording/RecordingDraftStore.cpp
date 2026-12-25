#include <OsmAndCore/QtExtensions.h>

#include "RecordingDraftStore.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QSqlError>
#include <QSqlQuery>
#include <QSqlRecord>
#include <QTimeZone>
#include <QUuid>
#include <cmath>
#include <utility>

RecordingDraftStore::RecordingDraftStore(const QString &path) : m_lock(path + QStringLiteral(".lock"))
{
}

void RecordingDraftStore::open(const QString &path)
{
    if (!QDir().mkpath(QFileInfo(path).absolutePath())) {
        m_error = QCoreApplication::translate("TrackRecorder", "Could not create the recording directory.");
        return;
    }
    m_lock.setStaleLockTime(0);
    if (!m_lock.tryLock()) {
        m_error = m_lock.error() == QLockFile::LockFailedError
            ? QCoreApplication::translate("TrackRecorder", "Trip recording is open in another osmlin window.")
            : QCoreApplication::translate("TrackRecorder", "Could not lock the recording database.");
        return;
    }
    m_database = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), QUuid::createUuid().toString());
    m_database.setDatabaseName(path);
    if (!m_database.open()) {
        m_error = QCoreApplication::translate("TrackRecorder", "Could not open the recording database.");
        return;
    }

    QSqlQuery query(m_database);
    if (!query.exec(QStringLiteral(
            "CREATE TABLE IF NOT EXISTS fixes (time INTEGER PRIMARY KEY, segment INTEGER NOT NULL,"
            " latitude REAL NOT NULL, longitude REAL NOT NULL, elevation REAL, accuracy REAL,"
            " speed REAL, name TEXT NOT NULL, stem TEXT NOT NULL, heart_rate INTEGER)"))
        || !query.exec(QStringLiteral(
            "CREATE TABLE IF NOT EXISTS segment_break (id INTEGER PRIMARY KEY CHECK (id = 1),"
            " time INTEGER NOT NULL)"))
        || !query.exec(QStringLiteral(
            "CREATE TABLE IF NOT EXISTS explicit_breaks (after_fix INTEGER PRIMARY KEY,"
            " marker_time INTEGER NOT NULL)"))
        || !query.exec(QStringLiteral(
            "CREATE TABLE IF NOT EXISTS waypoints (id INTEGER PRIMARY KEY AUTOINCREMENT,"
            " time INTEGER NOT NULL, latitude REAL NOT NULL, longitude REAL NOT NULL,"
            " name TEXT, category TEXT, description TEXT, track_name TEXT NOT NULL, stem TEXT NOT NULL,"
            " color TEXT, icon TEXT, background TEXT, address TEXT)"))) {
        m_error = QCoreApplication::translate("TrackRecorder", "Could not initialize the recording database.");
        m_database.close();
        return;
    }
    if (!m_database.record(QStringLiteral("fixes")).contains(QStringLiteral("heart_rate"))
        && !query.exec(QStringLiteral("ALTER TABLE fixes ADD COLUMN heart_rate INTEGER"))) {
        m_error = QCoreApplication::translate("TrackRecorder", "Could not update the recording database.");
        m_database.close();
        return;
    }
    // Older drafts only record live segment numbers, not why a boundary was
    // created. Keep those rows distinguishable from fixes recorded after this
    // migration, whose explicit boundaries have separate marker timestamps.
    if (!m_database.record(QStringLiteral("fixes")).contains(QStringLiteral("boundary_known"))
        && !query.exec(QStringLiteral("ALTER TABLE fixes ADD COLUMN boundary_known INTEGER NOT NULL DEFAULT 0"))) {
        m_error = QCoreApplication::translate("TrackRecorder", "Could not update the recording database.");
        m_database.close();
        return;
    }
    for (const auto &column : {QStringLiteral("sensor_speed"), QStringLiteral("sensor_cadence"),
                               QStringLiteral("sensor_distance")}) {
        if (!m_database.record(QStringLiteral("fixes")).contains(column)
            && !query.exec(QStringLiteral("ALTER TABLE fixes ADD COLUMN ") + column + QStringLiteral(" REAL"))) {
            m_error = QCoreApplication::translate("TrackRecorder", "Could not update the recording database.");
            m_database.close();
            return;
        }
    }
    for (const auto &column : {QStringLiteral("color"), QStringLiteral("icon"),
                               QStringLiteral("background"), QStringLiteral("address")}) {
        if (!m_database.record(QStringLiteral("waypoints")).contains(column)
            && !query.exec(QStringLiteral("ALTER TABLE waypoints ADD COLUMN ") + column + QStringLiteral(" TEXT"))) {
            m_error = QCoreApplication::translate("TrackRecorder", "Could not update recording database.");
            m_database.close();
            return;
        }
    }
}

RecordingDraftStore::~RecordingDraftStore()
{
    const auto connection = m_database.connectionName();
    m_database = {};
    if (!connection.isEmpty())
        QSqlDatabase::removeDatabase(connection);
}

bool RecordingDraftStore::restore(Snapshot &snapshot)
{
    QSqlQuery query(m_database);
    if (!query.exec(QStringLiteral(
            "SELECT time, segment, latitude, longitude, elevation, accuracy, speed, name, stem, heart_rate,"
            " sensor_speed, sensor_cadence, sensor_distance"
            " FROM fixes ORDER BY time"))) {
        m_error = QCoreApplication::translate("TrackRecorder", "Could not recover the unfinished recording.");
        m_database.close();
        return false;
    }
    qint64 previousSegment = -1;
    while (query.next()) {
        const auto segment = query.value(1).toLongLong();
        QGeoCoordinate coordinate(query.value(2).toDouble(), query.value(3).toDouble());
        if (!query.isNull(4))
            coordinate.setAltitude(query.value(4).toDouble());
        QGeoPositionInfo fix(coordinate, QDateTime::fromMSecsSinceEpoch(query.value(0).toLongLong(), QTimeZone::UTC));
        if (!query.isNull(5))
            fix.setAttribute(QGeoPositionInfo::HorizontalAccuracy, query.value(5).toDouble());
        if (!query.isNull(6))
            fix.setAttribute(QGeoPositionInfo::GroundSpeed, query.value(6).toDouble());
        snapshot.trackName = query.value(7).toString();
        snapshot.fileStem = query.value(8).toString();
        const auto heartRate = query.value(9).toInt();
        RecordingMetrics::CyclingSample cycling;
        for (const auto &entry : {std::pair{10, &cycling.speed}, std::pair{11, &cycling.cadence},
                                  std::pair{12, &cycling.distance}}) {
            if (!query.isNull(entry.first)) {
                const double value = query.value(entry.first).toDouble();
                if (std::isfinite(value) && value >= 0)
                    *entry.second = value;
            }
        }
        snapshot.metrics.append(fix, heartRate > 0 && heartRate <= 65535 ? std::optional<int>(heartRate) : std::nullopt,
                         cycling, segment != previousSegment);
        previousSegment = segment;
    }
    if (query.lastError().isValid()) {
        m_error = QCoreApplication::translate("TrackRecorder", "Could not recover the unfinished recording.");
        m_database.close();
        return false;
    }
    if (snapshot.metrics.pointCount()) {
        if (!query.exec(QStringLiteral("SELECT time FROM segment_break WHERE id = 1"))) {
            m_error = QCoreApplication::translate("TrackRecorder", "Could not recover the recording segment.");
            m_database.close();
            return false;
        }
        snapshot.segmentPending = query.next() && query.value(0).toLongLong()
            == snapshot.metrics.segments().constLast().constLast().position.timestamp().toMSecsSinceEpoch();
        if (query.lastError().isValid()) {
            m_error = QCoreApplication::translate("TrackRecorder", "Could not recover the recording segment.");
            m_database.close();
            return false;
        }
    }
    if (!query.exec(QStringLiteral(
            "SELECT id, time, latitude, longitude, name, category, description, track_name, stem,"
            " color, icon, background, address"
            " FROM waypoints ORDER BY id"))) {
        m_error = QCoreApplication::translate("TrackRecorder", "Could not recover the recording waypoints.");
        m_database.close();
        return false;
    }
    while (query.next()) {
        snapshot.waypoints.append({query.value(0).toLongLong(),
                            QPointF(query.value(3).toDouble(), query.value(2).toDouble()),
                            QDateTime::fromMSecsSinceEpoch(query.value(1).toLongLong(), QTimeZone::UTC),
                            query.value(4).toString(), query.value(5).toString(), query.value(6).toString(),
                           query.value(9).toString(), query.value(10).toString(), query.value(11).toString(),
                           query.value(12).toString()});
        if (snapshot.trackName.isEmpty()) {
            snapshot.trackName = query.value(7).toString();
            snapshot.fileStem = query.value(8).toString();
        }
    }
    if (query.lastError().isValid()) {
        m_error = QCoreApplication::translate("TrackRecorder", "Could not recover the recording waypoints.");
        m_database.close();
        return false;
    }
    return true;
}


bool RecordingDraftStore::insertWaypoint(Waypoint &point, const QString &trackName, const QString &stem)
{
    QSqlQuery query(m_database);
    query.prepare(QStringLiteral(
        "INSERT INTO waypoints (time, latitude, longitude, name, category, description, track_name, stem,"
        " color, icon, background, address) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)"));
    query.addBindValue(point.time.toMSecsSinceEpoch());
    query.addBindValue(point.location.y());
    query.addBindValue(point.location.x());
    query.addBindValue(point.name);
    query.addBindValue(point.category);
    query.addBindValue(point.description);
    query.addBindValue(trackName);
    query.addBindValue(stem);
    query.addBindValue(point.color);
    query.addBindValue(point.icon);
    query.addBindValue(point.background);
    query.addBindValue(point.address);
    if (!query.exec())
        return false;
    point.id = query.lastInsertId().toLongLong();
    return true;
}

bool RecordingDraftStore::updateWaypoint(const Waypoint &point)
{
    QSqlQuery query(m_database);
    query.prepare(QStringLiteral(
        "UPDATE waypoints SET time = ?, name = ?, category = ?, description = ?, color = ?, icon = ?, background = ?, address = ?"
        " WHERE id = ?"));
    query.addBindValue(point.time.toMSecsSinceEpoch());
    query.addBindValue(point.name);
    query.addBindValue(point.category);
    query.addBindValue(point.description);
    query.addBindValue(point.color);
    query.addBindValue(point.icon);
    query.addBindValue(point.background);
    query.addBindValue(point.address);
    query.addBindValue(point.id);
    return query.exec() && query.numRowsAffected() == 1;
}

bool RecordingDraftStore::removeWaypoint(qint64 id)
{
    QSqlQuery query(m_database);
    query.prepare(QStringLiteral("DELETE FROM waypoints WHERE id = ?"));
    query.addBindValue(id);
    return query.exec() && query.numRowsAffected() == 1;
}

bool RecordingDraftStore::startSegment(qint64 afterFix)
{
    if (!m_database.transaction())
        return false;
    QSqlQuery query(m_database);
    query.prepare(QStringLiteral("INSERT OR REPLACE INTO explicit_breaks (after_fix, marker_time) VALUES (?, ?)"));
    query.addBindValue(afterFix);
    query.addBindValue(QDateTime::currentMSecsSinceEpoch());
    if (!query.exec()) {
        m_database.rollback();
        return false;
    }
    query.prepare(QStringLiteral("INSERT OR REPLACE INTO segment_break VALUES (1, ?)"));
    query.addBindValue(afterFix);
    if (!query.exec() || !m_database.commit()) {
        m_database.rollback();
        return false;
    }
    return true;
}

bool RecordingDraftStore::insertFix(const RecordingMetrics::RecordedFix &fix, int segment,
                                    const QString &name, const QString &stem)
{
    const auto coordinate = fix.position.coordinate();
    const auto accuracy = fix.position.attribute(QGeoPositionInfo::HorizontalAccuracy);
    const auto speed = fix.position.attribute(QGeoPositionInfo::GroundSpeed);
    QSqlQuery query(m_database);
    query.prepare(QStringLiteral(
        "INSERT INTO fixes (time, segment, latitude, longitude, elevation, accuracy, speed, name, stem, heart_rate,"
        " sensor_speed, sensor_cadence, sensor_distance, boundary_known)"
        " VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, 1)"));
    query.addBindValue(fix.position.timestamp().toMSecsSinceEpoch());
    query.addBindValue(segment);
    query.addBindValue(coordinate.latitude());
    query.addBindValue(coordinate.longitude());
    query.addBindValue(std::isfinite(coordinate.altitude()) ? QVariant(coordinate.altitude()) : QVariant());
    query.addBindValue(accuracy);
    query.addBindValue(speed);
    query.addBindValue(name);
    query.addBindValue(stem);
    query.addBindValue(fix.heartRate ? QVariant(*fix.heartRate) : QVariant());
    for (const auto &value : {fix.cycling.speed, fix.cycling.cadence, fix.cycling.distance})
        query.addBindValue(value ? QVariant(*value) : QVariant());
    return query.exec();
}

bool RecordingDraftStore::boundaries(const RecordingMetrics &metrics, QList<RecordingSplitEvent> &events,
                                     QList<const RecordingMetrics::RecordedFix *> &fixesOut)
{
    QSqlQuery boundaries(m_database);
    if (!boundaries.exec(QStringLiteral("SELECT time, segment, boundary_known FROM fixes ORDER BY time"))) {
        m_error = QCoreApplication::translate("TrackRecorder", "Could not read recording boundaries.");
        return false;
    }
    qint64 previousSegment = -1;
    for (const auto &fixes : metrics.segments()) {
        for (const auto &sample : fixes) {
            if (!boundaries.next()
                || boundaries.value(0).toLongLong() != sample.position.timestamp().toMSecsSinceEpoch()) {
                m_error = QCoreApplication::translate("TrackRecorder", "Recording boundaries do not match the stored points.");
                return false;
            }
            const auto segmentId = boundaries.value(1).toLongLong();
            const bool legacyBoundary = previousSegment >= 0 && segmentId != previousSegment
                && !boundaries.value(2).toBool();
            events.append({boundaries.value(0).toLongLong(), int(fixesOut.size()), false, legacyBoundary});
            fixesOut.append(&sample);
            previousSegment = segmentId;
        }
    }
    if (boundaries.next() || boundaries.lastError().isValid()
        || !boundaries.exec(QStringLiteral("SELECT marker_time FROM explicit_breaks ORDER BY marker_time"))) {
        m_error = QCoreApplication::translate("TrackRecorder", "Could not read recording boundaries.");
        return false;
    }
    while (boundaries.next())
        events.append({boundaries.value(0).toLongLong(), -1, true, false});
    if (boundaries.lastError().isValid()) {
        m_error = QCoreApplication::translate("TrackRecorder", "Could not read recording boundaries.");
        return false;
    }
    return true;
}

bool RecordingDraftStore::clear()
{
    QSqlQuery query(m_database);
    if (!m_database.transaction() || !query.exec(QStringLiteral("DELETE FROM fixes"))
        || !query.exec(QStringLiteral("DELETE FROM segment_break"))
        || !query.exec(QStringLiteral("DELETE FROM explicit_breaks"))
        || !query.exec(QStringLiteral("DELETE FROM waypoints")) || !m_database.commit()) {
        m_database.rollback();
        return false;
    }
    return true;
}
