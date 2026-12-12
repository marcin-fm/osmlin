#include <OsmAndCore/QtExtensions.h>

#include "TrackRecorder.h"
#include "settings/ApplicationProfiles.h"
#include "location/MapLocation.h"
#include "TrackActivity.h"
#include "ElevationAnalysis.h"

#include <OsmAndCore/GpxDocument.h>

#include <QDir>
#include <QFileInfo>
#include <QHash>
#include <QMap>
#include <QSet>
#include <QSettings>
#include <QColor>
#include <QSqlError>
#include <QSqlQuery>
#include <QSqlRecord>
#include <QTimeZone>
#include <QUuid>

#include <algorithm>
#include <cmath>
#include <utility>
#include "RecordingSplit.h"

namespace {
constexpr qint64 segmentGapMs = 180000;

QString optionsKey(const ApplicationProfiles *profiles)
{
    return QStringLiteral("recording/options/")
        + (profiles ? profiles->active() : QStringLiteral("default"));
}

QString defaultActivity(const ApplicationProfiles *profiles)
{
    if (!profiles)
        return {};
    static const QHash<QString, QString> defaults{
        {QStringLiteral("bicycle"), QStringLiteral("road_cycling")},
        {QStringLiteral("boat"), QStringLiteral("motorboat")},
        {QStringLiteral("car"), QStringLiteral("car")},
        {QStringLiteral("motorcycle"), QStringLiteral("adventure_motorcycling")},
        {QStringLiteral("horse"), QStringLiteral("horse_riding")},
        {QStringLiteral("moped"), QStringLiteral("motor_scooter")},
        {QStringLiteral("pedestrian"), QStringLiteral("walking")},
        {QStringLiteral("ski"), QStringLiteral("skiing")},
        {QStringLiteral("train"), QStringLiteral("train_riding")},
        {QStringLiteral("truck"), QStringLiteral("truck_hgv")}};
    auto id = profiles->active();
    if (const auto found = defaults.constFind(id); found != defaults.cend())
        return *found;
    QHash<QString, QString> parents;
    for (const auto &row : profiles->profiles()) {
        const auto profile = row.toMap();
        parents.insert(profile.value(QStringLiteral("id")).toString(),
                       profile.value(QStringLiteral("parent")).toString());
    }
    QSet<QString> visited{id};
    for (id = parents.value(id); !id.isEmpty() && !visited.contains(id); id = parents.value(id)) {
        if (const auto found = defaults.constFind(id); found != defaults.cend())
            return *found;
        visited.insert(id);
    }
    return {};
}
}

TrackRecorder::TrackRecorder(Tracks &tracks, MapLocation &location, const QString &databasePath,
                             QSettings *settings, const ApplicationProfiles *profiles,
                             std::function<std::optional<int>()> heartRate,
                             std::function<CyclingSample()> cycling)
    : m_tracks(tracks), m_location(location), m_settings(settings), m_profiles(profiles),
      m_heartRate(std::move(heartRate)),
      m_cycling(std::move(cycling)),
      m_lock(databasePath + QStringLiteral(".lock"))
{
    restoreOptions();
    if (m_settings)
        m_shown = m_settings->value(QStringLiteral("recording/shown"), true).toBool();
    if (m_profiles)
        connect(m_profiles, &ApplicationProfiles::activeChanged, this, &TrackRecorder::restoreOptions);

    if (!QDir().mkpath(QFileInfo(databasePath).absolutePath())) {
        setError(tr("Could not create the recording directory."));
        return;
    }
    m_lock.setStaleLockTime(0);
    if (!m_lock.tryLock()) {
        setError(m_lock.error() == QLockFile::LockFailedError
            ? tr("Trip recording is open in another osmlin window.")
            : tr("Could not lock the recording database."));
        return;
    }
    m_database = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), QUuid::createUuid().toString());
    m_database.setDatabaseName(databasePath);
    if (!m_database.open()) {
        setError(tr("Could not open the recording database."));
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
        setError(tr("Could not initialize the recording database."));
        m_database.close();
        return;
    }
    if (!m_database.record(QStringLiteral("fixes")).contains(QStringLiteral("heart_rate"))
        && !query.exec(QStringLiteral("ALTER TABLE fixes ADD COLUMN heart_rate INTEGER"))) {
        setError(tr("Could not update the recording database."));
        m_database.close();
        return;
    }
    // Older drafts only record live segment numbers, not why a boundary was
    // created. Keep those rows distinguishable from fixes recorded after this
    // migration, whose explicit boundaries have separate marker timestamps.
    if (!m_database.record(QStringLiteral("fixes")).contains(QStringLiteral("boundary_known"))
        && !query.exec(QStringLiteral("ALTER TABLE fixes ADD COLUMN boundary_known INTEGER NOT NULL DEFAULT 0"))) {
        setError(tr("Could not update the recording database."));
        m_database.close();
        return;
    }
    for (const auto &column : {QStringLiteral("sensor_speed"), QStringLiteral("sensor_cadence"),
                               QStringLiteral("sensor_distance")}) {
        if (!m_database.record(QStringLiteral("fixes")).contains(column)
            && !query.exec(QStringLiteral("ALTER TABLE fixes ADD COLUMN ") + column + QStringLiteral(" REAL"))) {
            setError(tr("Could not update the recording database."));
            m_database.close();
            return;
        }
    }
    for (const auto &column : {QStringLiteral("color"), QStringLiteral("icon"),
                               QStringLiteral("background"), QStringLiteral("address")}) {
        if (!m_database.record(QStringLiteral("waypoints")).contains(column)
            && !query.exec(QStringLiteral("ALTER TABLE waypoints ADD COLUMN ") + column + QStringLiteral(" TEXT"))) {
            setError(tr("Could not update recording database."));
            m_database.close();
            return;
        }
    }
    restoreDraft();
    if (!m_database.isOpen()) {
        resetDraftData();
        return;
    }
    connect(&m_location, &MapLocation::recordingFix, this, &TrackRecorder::recordFix);
    connect(&m_location, &MapLocation::updatesStopped, this, &TrackRecorder::pause);
    connect(&m_location, &MapLocation::suspending, this, [this] {
        if (m_state == Recording && m_pointCount && !m_segmentPending && !startNewSegment())
            pause();
    });
}

TrackRecorder::~TrackRecorder()
{
    const auto connection = m_database.connectionName();
    m_database = {};
    if (!connection.isEmpty())
        QSqlDatabase::removeDatabase(connection);
}

TrackRecorder::State TrackRecorder::state() const
{
    return m_state;
}

int TrackRecorder::pointCount() const
{
    return m_pointCount;
}

bool TrackRecorder::canSave() const
{
    return m_pointCount > 0 || !m_waypoints.isEmpty();
}

QString TrackRecorder::error() const
{
    return m_error;
}

QList<QGeoPositionInfo> TrackRecorder::recordedPositions() const
{
    QList<QGeoPositionInfo> result;
    for (const auto &segment : m_segments)
        for (const auto &fix : segment)
            result.append(fix.position);
    return result;
}

QList<Tracks::Segment> TrackRecorder::visibleSegments() const
{
    QList<Tracks::Segment> result;
    if (!m_shown)
        return result;
    for (const auto &fixes : m_segments) {
        if (fixes.size() < 2)
            continue;
        Tracks::Segment segment{{}, 0, {}};
        segment.points.reserve(fixes.size());
        for (const auto &fix : fixes)
            segment.points.append({fix.position.coordinate().longitude(), fix.position.coordinate().latitude()});
        result.append(std::move(segment));
    }
    return result;
}

void TrackRecorder::setShown(bool shown)
{
    if (m_shown == shown)
        return;
    if (m_settings) {
        m_settings->setValue(QStringLiteral("recording/shown"), shown);
        m_settings->sync();
        if (m_settings->status() != QSettings::NoError) {
            m_settings->setValue(QStringLiteral("recording/shown"), m_shown);
            setError(tr("Could not save track settings."));
            return;
        }
    }
    m_shown = shown;
    setError({});
    emit visibilityChanged();
}

QVariantList TrackRecorder::waypoints() const
{
    QVariantList result;
    result.reserve(m_waypoints.size());
    for (const auto &point : m_waypoints) {
        result.append(QVariantMap{
            {QStringLiteral("id"), point.id},
            {QStringLiteral("location"), point.location},
            {QStringLiteral("name"), point.name},
            {QStringLiteral("category"), point.category},
            {QStringLiteral("description"), point.description},
            {QStringLiteral("color"), point.color},
            {QStringLiteral("icon"), point.icon},
            {QStringLiteral("background"), point.background},
            {QStringLiteral("address"), point.address}});
    }
    return result;
}

bool TrackRecorder::addWaypoint(const QPointF &location, const QString &name,
                                const QString &category, const QString &description,
                                const QVariantMap &appearance)
{
    if (m_state == Idle || !QGeoCoordinate(location.y(), location.x()).isValid()) {
        setError(tr("There is no recording for this waypoint."));
        return false;
    }
    const auto color = appearance.value(QStringLiteral("color")).toString();
    const auto icon = appearance.value(QStringLiteral("icon")).toString();
    const auto background = appearance.value(QStringLiteral("background")).toString();
    const auto address = appearance.value(QStringLiteral("address")).toString();
    if (!color.isEmpty() && !QColor::fromString(color).isValid()) {
        setError(tr("Enter a color such as #e6a530."));
        return false;
    }
    const auto time = QDateTime::currentDateTimeUtc();
    startDraft(time);
    QSqlQuery query(m_database);
    query.prepare(QStringLiteral(
        "INSERT INTO waypoints (time, latitude, longitude, name, category, description, track_name, stem,"
        " color, icon, background, address) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)"));
    query.addBindValue(time.toMSecsSinceEpoch());
    query.addBindValue(location.y());
    query.addBindValue(location.x());
    query.addBindValue(name);
    query.addBindValue(category);
    query.addBindValue(description);
    query.addBindValue(m_trackName);
    query.addBindValue(m_fileStem);
    query.addBindValue(color);
    query.addBindValue(icon);
    query.addBindValue(background);
    query.addBindValue(address);
    if (!query.exec()) {
        setError(tr("Could not store the recording waypoint."));
        return false;
    }
    m_waypoints.append({query.lastInsertId().toLongLong(), location, time, name, category, description,
                        color, icon, background, address});
    setError({});
    emit waypointsChanged();
    emit pointsChanged();
    return true;
}

bool TrackRecorder::updateWaypoint(qint64 id, const QString &name, const QString &category,
                                   const QString &description, const QVariantMap &appearance)
{
    const auto point = std::find_if(m_waypoints.begin(), m_waypoints.end(),
                                    [id](const auto &value) { return value.id == id; });
    if (point == m_waypoints.end()) {
        setError(tr("Could not update the recording waypoint."));
        return false;
    }
    const auto color = appearance.value(QStringLiteral("color"), point->color).toString();
    const auto icon = appearance.value(QStringLiteral("icon"), point->icon).toString();
    const auto background = appearance.value(QStringLiteral("background"), point->background).toString();
    const auto address = appearance.value(QStringLiteral("address"), point->address).toString();
    if (!color.isEmpty() && !QColor::fromString(color).isValid()) {
        setError(tr("Enter a color such as #e6a530."));
        return false;
    }
    const auto time = QDateTime::currentDateTimeUtc();
    QSqlQuery query(m_database);
    query.prepare(QStringLiteral(
        "UPDATE waypoints SET time = ?, name = ?, category = ?, description = ?, color = ?, icon = ?, background = ?, address = ?"
        " WHERE id = ?"));
    query.addBindValue(time.toMSecsSinceEpoch());
    query.addBindValue(name);
    query.addBindValue(category);
    query.addBindValue(description);
    query.addBindValue(color);
    query.addBindValue(icon);
    query.addBindValue(background);
    query.addBindValue(address);
    query.addBindValue(id);
    if (!query.exec() || query.numRowsAffected() != 1) {
        setError(tr("Could not update the recording waypoint."));
        return false;
    }
    point->time = time;
    point->name = name;
    point->category = category;
    point->description = description;
    point->color = color;
    point->icon = icon;
    point->background = background;
    point->address = address;
    setError({});
    emit waypointsChanged();
    emit pointsChanged();
    return true;
}

bool TrackRecorder::removeWaypoint(qint64 id)
{
    const auto point = std::find_if(m_waypoints.begin(), m_waypoints.end(),
                                    [id](const auto &value) { return value.id == id; });
    QSqlQuery query(m_database);
    query.prepare(QStringLiteral("DELETE FROM waypoints WHERE id = ?"));
    query.addBindValue(id);
    if (point == m_waypoints.end() || !query.exec() || query.numRowsAffected() != 1) {
        setError(tr("Could not remove the recording waypoint."));
        return false;
    }
    m_waypoints.erase(point);
    if (m_waypoints.isEmpty() && m_pointCount == 0) {
        m_trackName.clear();
        m_fileStem.clear();
        if (m_state == Paused)
            setState(Idle);
    }
    setError({});
    emit waypointsChanged();
    emit pointsChanged();
    return true;
}

void TrackRecorder::start()
{
    if (!m_database.isOpen() || m_state == Recording)
        return;
    // Android starts a new segment whenever recording is resumed. Persist the
    // boundary before accepting fixes so it also survives another interruption.
    if (m_state == Paused && m_pointCount && !m_segmentPending && !startNewSegment())
        return;
    setError({});
    setState(Recording);
    if (!m_location.startUpdates())
        setState(m_pointCount || !m_waypoints.isEmpty() ? Paused : Idle);
}

void TrackRecorder::pause()
{
    if (m_state == Recording)
        setState(Paused);
}

bool TrackRecorder::startNewSegment()
{
    if (!m_pointCount || m_state == Idle || m_segmentPending)
        return false;
    if (!m_database.transaction()) {
        setError(tr("Could not start a new segment."));
        return false;
    }
    QSqlQuery query(m_database);
    query.prepare(QStringLiteral("INSERT OR REPLACE INTO explicit_breaks (after_fix, marker_time) VALUES (?, ?)"));
    query.addBindValue(m_segments.constLast().constLast().position.timestamp().toMSecsSinceEpoch());
    query.addBindValue(QDateTime::currentMSecsSinceEpoch());
    if (!query.exec()) {
        m_database.rollback();
        setError(tr("Could not start a new segment."));
        return false;
    }
    query.prepare(QStringLiteral("INSERT OR REPLACE INTO segment_break VALUES (1, ?)"));
    query.addBindValue(m_segments.constLast().constLast().position.timestamp().toMSecsSinceEpoch());
    if (!query.exec() || !m_database.commit()) {
        m_database.rollback();
        setError(tr("Could not start a new segment."));
        return false;
    }
    m_segmentPending = true;
    setError({});
    emit pointsChanged();
    return true;
}

bool TrackRecorder::setOptions(int interval, int minimumDistance, int maximumAccuracy, int minimumSpeed)
{
    if (interval < 0 || interval > 300 || minimumDistance < 0 || minimumDistance > 50
        || maximumAccuracy < 0 || maximumAccuracy > 100 || minimumSpeed < -1 || minimumSpeed > 7)
        return false;
    if (interval == m_interval && minimumDistance == m_minimumDistance
        && maximumAccuracy == m_maximumAccuracy && minimumSpeed == m_minimumSpeed)
        return true;
    m_interval = interval;
    m_minimumDistance = minimumDistance;
    m_maximumAccuracy = maximumAccuracy;
    m_minimumSpeed = minimumSpeed;
    saveOptions();
    emit optionsChanged();
    return true;
}

bool TrackRecorder::setActivity(const QString &activity)
{
    if (!activity.isEmpty() && TrackActivity::label(activity).isEmpty())
        return false;
    if (activity == m_activity) {
        saveOptions(true);
        return true;
    }
    m_activity = activity;
    saveOptions(true);
    emit optionsChanged();
    return true;
}

bool TrackRecorder::setAutoSplit(bool enabled)
{
    if (m_autoSplit == enabled)
        return true;
    if (m_settings) {
        const auto key = optionsKey(m_profiles);
        auto options = m_settings->value(key).toMap();
        options.insert(QStringLiteral("autoSplit"), enabled);
        m_settings->setValue(key, options);
        m_settings->sync();
        if (m_settings->status() != QSettings::NoError) {
            options.insert(QStringLiteral("autoSplit"), m_autoSplit);
            m_settings->setValue(key, options);
            setError(tr("Could not save track settings."));
            return false;
        }
    }
    m_autoSplit = enabled;
    setError({});
    emit optionsChanged();
    return true;
}

QVariantList TrackRecorder::activityOptions() const
{
    return TrackActivity::options();
}

void TrackRecorder::saveOptions(bool saveActivity)
{
    if (m_settings) {
        const auto key = optionsKey(m_profiles);
        auto options = m_settings->value(key).toMap();
        options.insert(QStringLiteral("interval"), m_interval);
        options.insert(QStringLiteral("distance"), m_minimumDistance);
        options.insert(QStringLiteral("accuracy"), m_maximumAccuracy);
        options.insert(QStringLiteral("speed"), m_minimumSpeed);
        options.insert(QStringLiteral("autoSplit"), m_autoSplit);
        if (saveActivity)
            options.insert(QStringLiteral("activity"), m_activity);
        m_settings->setValue(key, options);
    }
}

void TrackRecorder::restoreOptions()
{
    if (!m_settings)
        return;
    const auto options = m_settings->value(optionsKey(m_profiles)).toMap();
    m_interval = qBound(0, options.value(QStringLiteral("interval"), 5).toInt(), 300);
    m_minimumDistance = qBound(0, options.value(QStringLiteral("distance"), 0).toInt(), 50);
    m_maximumAccuracy = qBound(0, options.value(QStringLiteral("accuracy"), 50).toInt(), 100);
    m_minimumSpeed = qBound(-1, options.value(QStringLiteral("speed"), 0).toInt(), 7);
    m_autoSplit = options.value(QStringLiteral("autoSplit"), true).toBool();
    const auto savedActivity = options.constFind(QStringLiteral("activity"));
    const auto activity = savedActivity == options.cend() ? defaultActivity(m_profiles) : savedActivity->toString();
    m_activity = TrackActivity::label(activity).isEmpty() ? QString() : activity;
    emit optionsChanged();
}

bool TrackRecorder::passesQualityFilters(const QGeoPositionInfo &fix) const
{
    if (!fix.isValid())
        return false;
    const auto accuracy = fix.attribute(QGeoPositionInfo::HorizontalAccuracy);
    const auto speed = static_cast<float>(fix.attribute(QGeoPositionInfo::GroundSpeed));
    if (m_maximumAccuracy > 0 && !(accuracy >= 0 && accuracy <= m_maximumAccuracy))
        return false;
    constexpr float androidMotionThreshold = 0.000001f; // Android stores the "> 0" option as a float, in m/s.
    return m_minimumSpeed == -1 ? speed >= androidMotionThreshold
                                : m_minimumSpeed == 0 || speed >= m_minimumSpeed / 3.6f;
}

QDateTime TrackRecorder::recordingTimestamp(const QDateTime &fixTime, const QDateTime &now)
{
    constexpr qint64 locationTimeIntervalMs = 28LL * 24 * 60 * 60 * 1000;
    const auto delta = fixTime.msecsTo(now);
    return delta <= -locationTimeIntervalMs || delta >= locationTimeIntervalMs ? now : fixTime;
}

void TrackRecorder::recordFix(const QGeoPositionInfo &fix)
{
    if (m_state != Recording || !passesQualityFilters(fix))
        return;

    auto recordedFix = fix;
    recordedFix.setTimestamp(recordingTimestamp(fix.timestamp(), QDateTime::currentDateTimeUtc()));

    const auto accuracy = fix.attribute(QGeoPositionInfo::HorizontalAccuracy);
    const auto speed = fix.attribute(QGeoPositionInfo::GroundSpeed);
    const auto coordinate = fix.coordinate();
    const auto time = recordedFix.timestamp().toMSecsSinceEpoch();
    bool newSegment = m_segments.isEmpty() || m_segmentPending;
    if (!m_segments.isEmpty()) {
        const auto &last = m_segments.constLast().constLast().position;
        const auto elapsed = last.timestamp().msecsTo(recordedFix.timestamp());
        if (elapsed <= 0)
            return;
        // A pending segment has no preceding point for interval or distance
        // filtering, but stored timestamps must still increase.
        if (!m_segmentPending && (elapsed <= m_interval * 1000
            || last.coordinate().distanceTo(coordinate) < m_minimumDistance))
            return;
        newSegment = newSegment || elapsed > segmentGapMs;
    }

    startDraft(recordedFix.timestamp());

    auto heartRate = m_heartRate ? m_heartRate() : std::nullopt;
    if (heartRate && (*heartRate <= 0 || *heartRate > 65535))
        heartRate.reset();
    auto cycling = m_cycling ? m_cycling() : CyclingSample{};
    for (auto *value : {&cycling.speed, &cycling.cadence, &cycling.distance}) {
        if (*value && (!std::isfinite(**value) || **value < 0))
            value->reset();
    }
    QSqlQuery query(m_database);
    query.prepare(QStringLiteral(
        "INSERT INTO fixes (time, segment, latitude, longitude, elevation, accuracy, speed, name, stem, heart_rate,"
        " sensor_speed, sensor_cadence, sensor_distance, boundary_known)"
        " VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, 1)"));
    query.addBindValue(time);
    query.addBindValue(m_segments.size() - (newSegment ? 0 : 1));
    query.addBindValue(coordinate.latitude());
    query.addBindValue(coordinate.longitude());
    query.addBindValue(std::isfinite(coordinate.altitude()) ? QVariant(coordinate.altitude()) : QVariant());
    query.addBindValue(accuracy);
    query.addBindValue(speed);
    query.addBindValue(m_trackName);
    query.addBindValue(m_fileStem);
    query.addBindValue(heartRate ? QVariant(*heartRate) : QVariant());
    for (const auto &value : {cycling.speed, cycling.cadence, cycling.distance})
        query.addBindValue(value ? QVariant(*value) : QVariant());
    if (!query.exec()) {
        setError(tr("Could not store the track point. Recording paused."));
        setState(Paused);
        return;
    }
    appendFix(recordedFix, heartRate, cycling, newSegment);
    m_segmentPending = false;
    emit pointsChanged();
}

void TrackRecorder::startDraft(const QDateTime &time)
{
    if (m_trackName.isEmpty()) {
        m_trackName = time.toLocalTime().toString(QStringLiteral("yyyy-MM-dd_HH-mm-ss"));
        m_fileStem = m_trackName + u'_' + QUuid::createUuid().toString(QUuid::Id128).left(12);
    }
}

double TrackRecorder::tripAverageSpeed() const
{
    if (m_segments.isEmpty())
        return 0;
    const auto elapsed = m_segments.first().first().position.timestamp().msecsTo(
        m_segments.last().last().position.timestamp());
    return elapsed > 0 ? m_distance * 1000 / elapsed : 0;
}

void TrackRecorder::appendFix(const QGeoPositionInfo &fix, std::optional<int> heartRate,
                              const CyclingSample &cycling, bool newSegment)
{
    const auto speed = fix.attribute(QGeoPositionInfo::GroundSpeed);
    if (std::isfinite(speed) && speed > 0)
        m_maximumSpeed = std::max(m_maximumSpeed, speed);
    if (std::isfinite(speed) && speed > 0)
        m_hasRecordedSpeed = true;
    if (newSegment) {
        const auto [gain, loss] = ElevationAnalysis::differences(m_elevationSection);
        m_completedAscent += gain;
        m_completedDescent += loss;
        m_elevationSection.clear();
        m_segments.append(QList<RecordedFix>());
    } else {
        const auto &last = m_segments.constLast().constLast().position;
        const auto distance = last.coordinate().distanceTo(fix.coordinate());
        const auto elapsed = last.timestamp().msecsTo(fix.timestamp());
        m_distance += distance;
        m_durationMs += elapsed;
        const bool movingSpeed = (std::isfinite(speed) && speed > 0)
            || (!m_hasRecordedSpeed && (!std::isfinite(speed) || speed == 0) && elapsed > 0 && distance > 0);
        if (movingSpeed && elapsed > 0 && distance > elapsed / 10000.0)
            m_movingTimeMs += elapsed;
    }
    m_segments.last().append({fix, heartRate, cycling});
    const auto coordinate = fix.coordinate();
    const double altitude = coordinate.altitude();
    m_elevationSection.append({{coordinate.longitude(), coordinate.latitude()},
                               std::isfinite(altitude) ? altitude : qQNaN()});
    const auto [gain, loss] = ElevationAnalysis::differences(m_elevationSection);
    m_ascent = std::max(m_ascent, m_completedAscent + gain);
    m_descent = std::max(m_descent, m_completedDescent + loss);
    const auto [uphill, downhill] = ElevationAnalysis::lastSlopes(m_elevationSection);
    const auto updateSlope = [this](ElevationAnalysis::Slope &old, ElevationAnalysis::Slope value) {
        if (!value.valid)
            return;
        const auto &fixes = m_segments.constLast();
        bool hasRecordedSpeed = false;
        for (const auto &segment : m_segments) {
            for (qsizetype i = 0; i < segment.size(); ++i) {
                const auto &position = segment.at(i).position;
                double speed = position.attribute(QGeoPositionInfo::GroundSpeed);
                if (!std::isfinite(speed) || speed < 0)
                    speed = 0;
                if (speed > 0)
                    hasRecordedSpeed = true;
                else if (!hasRecordedSpeed && i > 0) {
                    const auto &previous = segment.at(i - 1).position;
                    const auto elapsed = previous.timestamp().msecsTo(position.timestamp());
                    if (elapsed > 0)
                        speed = previous.coordinate().distanceTo(position.coordinate()) * 1000 / elapsed;
                }
                if (&segment == &fixes && i >= value.start && i <= value.end)
                    value.maxSpeed = std::max(value.maxSpeed, speed);
            }
        }
        for (auto i = value.start + 1; i <= value.end; ++i) {
            const auto &previous = fixes.at(i - 1).position;
            const auto &current = fixes.at(i).position;
            const qint64 elapsed = std::max(qint64(0), previous.timestamp().msecsTo(current.timestamp()));
            const auto seconds = elapsed / 1000;
            if (seconds <= 0)
                continue;
            const double distance = previous.coordinate().distanceTo(current.coordinate());
            double speed = current.attribute(QGeoPositionInfo::GroundSpeed);
            if (!std::isfinite(speed) || speed == 0)
                speed = distance / seconds;
            if (speed > 0 && distance > elapsed / 10000.0)
                value.movingTimeMs += elapsed;
        }
        value.start += m_pointCount - m_elevationSection.size() + 1;
        if (!old.valid || value.start > old.start)
            old = value;
        else if (value.start == old.start) {
            old.elevation = std::max(old.elevation, value.elevation);
            old.distance = std::max(old.distance, value.distance);
            old.movingTimeMs = std::max(old.movingTimeMs, value.movingTimeMs);
            old.maxSpeed = std::max(old.maxSpeed, value.maxSpeed);
        }
    };
    updateSlope(m_lastUphillSlope, uphill);
    updateSlope(m_lastDownhillSlope, downhill);
    ++m_pointCount;
}

void TrackRecorder::restoreDraft()
{
    QSqlQuery query(m_database);
    if (!query.exec(QStringLiteral(
            "SELECT time, segment, latitude, longitude, elevation, accuracy, speed, name, stem, heart_rate,"
            " sensor_speed, sensor_cadence, sensor_distance"
            " FROM fixes ORDER BY time"))) {
        setError(tr("Could not recover the unfinished recording."));
        m_database.close();
        return;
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
        m_trackName = query.value(7).toString();
        m_fileStem = query.value(8).toString();
        const auto heartRate = query.value(9).toInt();
        CyclingSample cycling;
        for (const auto &entry : {std::pair{10, &cycling.speed}, std::pair{11, &cycling.cadence},
                                  std::pair{12, &cycling.distance}}) {
            if (!query.isNull(entry.first)) {
                const double value = query.value(entry.first).toDouble();
                if (std::isfinite(value) && value >= 0)
                    *entry.second = value;
            }
        }
        appendFix(fix, heartRate > 0 && heartRate <= 65535 ? std::optional<int>(heartRate) : std::nullopt,
                  cycling, segment != previousSegment);
        previousSegment = segment;
    }
    if (query.lastError().isValid()) {
        setError(tr("Could not recover the unfinished recording."));
        m_database.close();
        return;
    }
    if (m_pointCount) {
        if (!query.exec(QStringLiteral("SELECT time FROM segment_break WHERE id = 1"))) {
            setError(tr("Could not recover the recording segment."));
            m_database.close();
            return;
        }
        m_segmentPending = query.next() && query.value(0).toLongLong()
            == m_segments.constLast().constLast().position.timestamp().toMSecsSinceEpoch();
        if (query.lastError().isValid()) {
            setError(tr("Could not recover the recording segment."));
            m_database.close();
            return;
        }
    }
    if (!query.exec(QStringLiteral(
            "SELECT id, time, latitude, longitude, name, category, description, track_name, stem,"
            " color, icon, background, address"
            " FROM waypoints ORDER BY id"))) {
        setError(tr("Could not recover the recording waypoints."));
        m_database.close();
        return;
    }
    while (query.next()) {
        m_waypoints.append({query.value(0).toLongLong(),
                            QPointF(query.value(3).toDouble(), query.value(2).toDouble()),
                            QDateTime::fromMSecsSinceEpoch(query.value(1).toLongLong(), QTimeZone::UTC),
                            query.value(4).toString(), query.value(5).toString(), query.value(6).toString(),
                           query.value(9).toString(), query.value(10).toString(), query.value(11).toString(),
                           query.value(12).toString()});
        if (m_trackName.isEmpty()) {
            m_trackName = query.value(7).toString();
            m_fileStem = query.value(8).toString();
        }
    }
    if (query.lastError().isValid()) {
        setError(tr("Could not recover the recording waypoints."));
        m_database.close();
        return;
    }
    if (m_pointCount || !m_waypoints.isEmpty())
        setState(Paused);
}

bool TrackRecorder::finish()
{
    if (!canSave())
        return false;
    pause();
    return saveDraft() && clearDraft(Idle);
}

bool TrackRecorder::saveAndContinue()
{
    return canSave() && saveDraft() && clearDraft(m_state);
}

bool TrackRecorder::saveDraft()
{
    QMap<QDate, std::shared_ptr<OsmAnd::GpxDocument>> documents;
    const auto documentFor = [&](const QDateTime &time) {
        const auto date = time.toLocalTime().date();
        auto &document = documents[date];
        if (!document) {
            document = std::make_shared<OsmAnd::GpxDocument>();
            document->metadata = std::make_shared<OsmAnd::GpxDocument::Metadata>();
            document->metadata->name = m_trackName;
            document->metadata->timestamp = time;
            if (!m_activity.isEmpty()) {
                auto activity = std::make_shared<OsmAnd::GpxExtensions::GpxExtension>();
                activity->name = QStringLiteral("activity");
                activity->value = m_activity;
                document->metadata->addExtension(activity);
            }
        }
        return document;
    };
    QList<RecordingSplitEvent> events;
    QList<const RecordedFix *> allFixes;
    QSqlQuery boundaries(m_database);
    if (!boundaries.exec(QStringLiteral("SELECT time, segment, boundary_known FROM fixes ORDER BY time"))) {
        setError(tr("Could not read recording boundaries."));
        return false;
    }
    qint64 previousSegment = -1;
    for (const auto &fixes : std::as_const(m_segments)) {
        for (const auto &sample : fixes) {
            if (!boundaries.next()
                || boundaries.value(0).toLongLong() != sample.position.timestamp().toMSecsSinceEpoch()) {
                setError(tr("Recording boundaries do not match the stored points."));
                return false;
            }
            const auto segmentId = boundaries.value(1).toLongLong();
            const bool legacyBoundary = previousSegment >= 0 && segmentId != previousSegment
                && !boundaries.value(2).toBool();
            events.append({boundaries.value(0).toLongLong(), int(allFixes.size()), false, legacyBoundary});
            allFixes.append(&sample);
            previousSegment = segmentId;
        }
    }
    if (boundaries.next() || boundaries.lastError().isValid()
        || !boundaries.exec(QStringLiteral("SELECT marker_time FROM explicit_breaks ORDER BY marker_time"))) {
        setError(tr("Could not read recording boundaries."));
        return false;
    }
    while (boundaries.next())
        events.append({boundaries.value(0).toLongLong(), -1, true, false});
    if (boundaries.lastError().isValid()) {
        setError(tr("Could not read recording boundaries."));
        return false;
    }
    const auto groups = splitRecordedEvents(events, m_autoSplit);
    for (const auto &group : groups) {
        auto track = std::make_shared<OsmAnd::GpxDocument::Track>();
        track->name = m_trackName;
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
    // SavingTrackHelper.collectDBPoints exports by date, independently of
    // the in-memory waypoint list shown to the user.
    auto exportedWaypoints = m_waypoints;
    std::stable_sort(exportedWaypoints.begin(), exportedWaypoints.end(),
                     [](const RecordedWaypoint &a, const RecordedWaypoint &b) {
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
    for (auto it = documents.cbegin(); it != documents.cend(); ++it) {
        // The persisted per-draft UUID makes each dated path stable on retry.
        const QString fileName = m_fileStem + u'_' + it.key().toString(Qt::ISODate)
            + QStringLiteral(".gpx");
        if (!m_tracks.saveRecording(*it.value(), fileName, rawLinks.value(it.key()))) {
            setError(m_tracks.error());
            return false;
        }
    }
    return true;
}

void TrackRecorder::discard()
{
    if (m_database.isOpen())
        clearDraft(Idle);
}

bool TrackRecorder::clearDraft(State nextState)
{
    QSqlQuery query(m_database);
    if (!m_database.transaction() || !query.exec(QStringLiteral("DELETE FROM fixes"))
        || !query.exec(QStringLiteral("DELETE FROM segment_break"))
        || !query.exec(QStringLiteral("DELETE FROM explicit_breaks"))
        || !query.exec(QStringLiteral("DELETE FROM waypoints")) || !m_database.commit()) {
        m_database.rollback();
        pause();
        setError(tr("Could not clear the recording buffer."));
        return false;
    }
    const bool hadWaypoints = !m_waypoints.isEmpty();
    resetDraftData();
    setError({});
    setState(nextState);
    if (hadWaypoints)
        emit waypointsChanged();
    emit pointsChanged();
    return true;
}

void TrackRecorder::resetDraftData()
{
    m_segments.clear();
    m_waypoints.clear();
    m_trackName.clear();
    m_fileStem.clear();
    m_pointCount = 0;
    m_durationMs = 0;
    m_distance = 0;
    m_maximumSpeed = 0;
    m_ascent = m_descent = 0;
    m_completedAscent = m_completedDescent = 0;
    m_elevationSection.clear();
    m_lastUphillSlope = {};
    m_lastDownhillSlope = {};
    m_movingTimeMs = 0;
    m_hasRecordedSpeed = false;
    m_segmentPending = false;
}

void TrackRecorder::setState(State state)
{
    if (m_state == state)
        return;
    m_state = state;
    emit stateChanged();
}

void TrackRecorder::setError(const QString &error)
{
    if (m_error == error || (!m_database.isOpen() && !m_error.isEmpty()))
        return;
    m_error = error;
    emit errorChanged();
}
