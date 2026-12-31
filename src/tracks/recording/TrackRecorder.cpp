#include <OsmAndCore/QtExtensions.h>

#include "TrackRecorder.h"
#include "settings/ApplicationProfiles.h"
#include "location/MapLocation.h"
#include "tracks/TrackActivity.h"

#include <OsmAndCore/GpxDocument.h>

#include <QHash>
#include <QMap>
#include <QSet>
#include <QSettings>
#include <QColor>
#include <QUuid>

#include <algorithm>
#include <cmath>
#include <utility>
#include "tracks/recording/RecordingSplit.h"
#include "RecordingAssembly.h"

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
      m_store(databasePath)
{
    restoreOptions();
    if (m_settings)
        m_shown = m_settings->value(QStringLiteral("recording/shown"), true).toBool();
    if (m_profiles)
        connect(m_profiles, &ApplicationProfiles::activeChanged, this, &TrackRecorder::restoreOptions);

    m_store.open(databasePath);
    if (!m_store.isOpen()) {
        setError(m_store.error());
        return;
    }
    restoreDraft();
    if (!m_store.isOpen()) {
        resetDraftData();
        return;
    }
    connect(&m_location, &MapLocation::recordingFix, this, &TrackRecorder::recordFix);
    connect(&m_location, &MapLocation::updatesStopped, this, &TrackRecorder::pause);
    connect(&m_location, &MapLocation::suspending, this, [this] {
        if (m_state == Recording && m_metrics.pointCount() && !m_segmentPending && !startNewSegment())
            pause();
    });
}

TrackRecorder::~TrackRecorder() = default;

TrackRecorder::State TrackRecorder::state() const
{
    return m_state;
}

int TrackRecorder::pointCount() const
{
    return m_metrics.pointCount();
}

bool TrackRecorder::canSave() const
{
    return m_metrics.pointCount() > 0 || !m_waypoints.isEmpty();
}

QString TrackRecorder::error() const
{
    return m_error;
}

QList<QGeoPositionInfo> TrackRecorder::recordedPositions() const
{
    QList<QGeoPositionInfo> result;
    for (const auto &segment : m_metrics.segments())
        for (const auto &fix : segment)
            result.append(fix.position);
    return result;
}

QList<Tracks::Segment> TrackRecorder::visibleSegments() const
{
    QList<Tracks::Segment> result;
    if (!m_shown)
        return result;
    for (const auto &fixes : m_metrics.segments()) {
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
    RecordedWaypoint point{0, location, time, name, category, description, color, icon, background, address};
    if (!m_store.insertWaypoint(point, m_trackName, m_fileStem)) {
        setError(tr("Could not store the recording waypoint."));
        return false;
    }
    m_waypoints.append(point);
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
    auto updated = *point;
    updated.time = time;
    updated.name = name;
    updated.category = category;
    updated.description = description;
    updated.color = color;
    updated.icon = icon;
    updated.background = background;
    updated.address = address;
    if (!m_store.updateWaypoint(updated)) {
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
    if (point == m_waypoints.end() || !m_store.removeWaypoint(id)) {
        setError(tr("Could not remove the recording waypoint."));
        return false;
    }
    m_waypoints.erase(point);
    if (m_waypoints.isEmpty() && m_metrics.pointCount() == 0) {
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
    if (!m_store.isOpen() || m_state == Recording)
        return;
    // Android starts a new segment whenever recording is resumed. Persist the
    // boundary before accepting fixes so it also survives another interruption.
    if (m_state == Paused && m_metrics.pointCount() && !m_segmentPending && !startNewSegment())
        return;
    setError({});
    setState(Recording);
    if (!m_location.startUpdates())
        setState(m_metrics.pointCount() || !m_waypoints.isEmpty() ? Paused : Idle);
}

void TrackRecorder::pause()
{
    if (m_state == Recording)
        setState(Paused);
}

bool TrackRecorder::startNewSegment()
{
    if (!m_metrics.pointCount() || m_state == Idle || m_segmentPending)
        return false;
    if (!m_store.startSegment(m_metrics.segments().constLast().constLast().position.timestamp().toMSecsSinceEpoch())) {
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
    if (interval != m_interval && m_settings) {
        const auto key = optionsKey(m_profiles);
        auto options = m_settings->value(key).toMap();
        const auto marker = QStringLiteral("_archiveIntervalBaseline");
        if (options.contains(marker))
            options.insert(marker, QVariantMap{{QStringLiteral("edited"), true}});
        m_settings->setValue(key, options);
    }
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

    const auto coordinate = fix.coordinate();
    bool newSegment = m_metrics.segments().isEmpty() || m_segmentPending;
    if (!m_metrics.segments().isEmpty()) {
        const auto &last = m_metrics.segments().constLast().constLast().position;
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
    if (!m_store.insertFix({recordedFix, heartRate, cycling},
                           m_metrics.segments().size() - (newSegment ? 0 : 1), m_trackName, m_fileStem)) {
        setError(tr("Could not store the track point. Recording paused."));
        setState(Paused);
        return;
    }
    m_metrics.append(recordedFix, heartRate, cycling, newSegment);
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

void TrackRecorder::restoreDraft()
{
    RecordingDraftStore::Snapshot snapshot;
    if (!m_store.restore(snapshot)) {
        setError(m_store.error());
        return;
    }
    m_metrics = std::move(snapshot.metrics);
    m_waypoints = std::move(snapshot.waypoints);
    m_trackName = std::move(snapshot.trackName);
    m_fileStem = std::move(snapshot.fileStem);
    m_segmentPending = snapshot.segmentPending;
    if (m_metrics.pointCount() || !m_waypoints.isEmpty())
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
    QList<RecordingSplitEvent> events;
    QList<const RecordedFix *> allFixes;
    if (!m_store.boundaries(m_metrics, events, allFixes)) {
        setError(m_store.error());
        return false;
    }
    const auto assembled = RecordingAssembly::assemble(events, allFixes, m_waypoints,
                                                        m_autoSplit, m_trackName, m_activity);
    const auto &documents = assembled.documents;
    const auto &rawLinks = assembled.rawLinks;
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
    if (m_store.isOpen())
        clearDraft(Idle);
}

bool TrackRecorder::clearDraft(State nextState)
{
    if (!m_store.clear()) {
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
    m_metrics.clear();
    m_waypoints.clear();
    m_trackName.clear();
    m_fileStem.clear();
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
    if (m_error == error || (!m_store.isOpen() && !m_error.isEmpty()))
        return;
    m_error = error;
    emit errorChanged();
}
