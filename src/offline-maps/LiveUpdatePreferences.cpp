#include "MapDownloads.h"

#include "NetworkConnection.h"

#include <QDir>
#include <QFileInfo>
#include <QMetaObject>
#include <QPointer>
#include <QSettings>
#include <QTimeZone>
#include <QUrl>

#include <algorithm>

QString MapDownloads::liveSettingsKey(const QString &baseMap) const
{
    const auto region = MapCatalog::liveRegion(baseMap).toCaseFolded();
    return region.isEmpty() ? QString() : QStringLiteral("liveUpdates/") + QString::fromLatin1(QUrl::toPercentEncoding(region));
}

bool MapDownloads::automaticLiveUpdates() const
{
    return !m_settings || m_settings->value(QStringLiteral("liveUpdates/enabled"), true).toBool();
}

void MapDownloads::setAutomaticLiveUpdates(bool enabled)
{
    if (!m_settings || automaticLiveUpdates() == enabled)
        return;
    m_settings->setValue(QStringLiteral("liveUpdates/enabled"), enabled);
    emit automaticLiveUpdatesChanged();
    if (enabled)
        m_liveTimer.start(0);
}

void MapDownloads::runDueLiveUpdatesOnce()
{
    if (m_liveOneShot)
        return;
    m_liveOneShotFailed = false;
    m_liveOneShot = true;
    m_liveTimer.start(0);
}

LiveUpdateSchedule::Preferences MapDownloads::livePreferences(const QString &key) const
{
    if (!m_settings || key.isEmpty())
        return {};
    return LiveUpdateSchedule::readPreferences(m_settings->value(key + u"/frequency").toInt(),
        m_settings->value(key + u"/timeOfDay", LiveUpdateSchedule::Night).toInt(),
        m_settings->value(key + u"/wifiOnly").toBool());
}

QVariantMap MapDownloads::liveUpdatePreferences(const QString &baseMap) const
{
    const auto key = liveSettingsKey(baseMap);
    const auto preferences = livePreferences(key);
    const auto lastSuccessful = m_settings && !key.isEmpty()
        ? m_settings->value(key + u"/lastSuccessful").toDateTime() : QDateTime();
    const auto nextCheck = preferences.frequency != LiveUpdateSchedule::Off
        ? LiveUpdateSchedule::nextAttempt(readLiveSchedule(key)) : QDateTime();
    const auto region = MapCatalog::liveRegion(baseMap);
    const auto timestamp = region.isEmpty() ? 0 : liveDataTimestamp(baseMap, region);
    return {{QStringLiteral("frequency"), int(preferences.frequency)},
        {QStringLiteral("timeOfDay"), int(preferences.timeOfDay)},
        {QStringLiteral("wifiOnly"), preferences.wifiOnly},
        {QStringLiteral("lastSuccessful"), lastSuccessful},
        {QStringLiteral("nextCheck"), nextCheck},
        {QStringLiteral("dataThrough"), timestamp > 0
             ? QDateTime::fromMSecsSinceEpoch(timestamp, QTimeZone::UTC) : QDateTime()}};
}

void MapDownloads::setLiveUpdatePreferences(const QString &baseMap, int frequency, int timeOfDay, bool wifiOnly)
{
    const auto key = liveSettingsKey(baseMap);
    if (!m_settings || key.isEmpty() || !QFileInfo(QDir(m_directory).filePath(baseMap)).isFile())
        return;
    const auto preferences = LiveUpdateSchedule::readPreferences(frequency, timeOfDay, wifiOnly);
    const auto previous = livePreferences(key);
    if (preferences.frequency == previous.frequency && preferences.timeOfDay == previous.timeOfDay
        && preferences.wifiOnly == previous.wifiOnly)
        return;

    m_settings->setValue(key + u"/frequency", int(preferences.frequency));
    m_settings->setValue(key + u"/timeOfDay", int(preferences.timeOfDay));
    m_settings->setValue(key + u"/wifiOnly", preferences.wifiOnly);
    QPointer<MapDownloads> guard(this);
    if (preferences.frequency != previous.frequency || preferences.timeOfDay != previous.timeOfDay) {
        const auto now = QDateTime::currentDateTime();
        const auto oldSchedule = readLiveSchedule(key);
        const bool pendingInitial = oldSchedule.retry.isValid() && oldSchedule.retries == 0;
        const bool immediate = preferences.frequency != LiveUpdateSchedule::Off
            && (previous.frequency == LiveUpdateSchedule::Off || pendingInitial);
        writeLiveSchedule(key, LiveUpdateSchedule::initialCheck(now, preferences, immediate));
    } else {
        // A network restriction change does not alter the schedule, but it
        // still needs the same checked persistence and retry as schedule edits.
        syncLiveSchedule();
    }
    if (!guard)
        return;
    m_liveTimer.start(0);
}

LiveUpdateSchedule::Check MapDownloads::readLiveSchedule(const QString &key) const
{
    return {m_settings->value(key + u"/next").toDateTime(), m_settings->value(key + u"/retry").toDateTime(),
            std::clamp(m_settings->value(key + u"/retries").toInt(), 0, 2),
            m_settings->value(key + u"/weeklyScheduleGeneration").toInt() == 1,
            m_settings->value(key + u"/dailyScheduleGeneration").toInt() == 1};
}

void MapDownloads::writeLiveSchedule(const QString &key, const LiveUpdateSchedule::Check &schedule)
{
    m_settings->setValue(key + u"/next", schedule.next);
    m_settings->setValue(key + u"/retry", schedule.retry);
    m_settings->setValue(key + u"/retries", schedule.retries);
    if (schedule.fixedWeekly)
        m_settings->setValue(key + u"/weeklyScheduleGeneration", 1);
    else
        m_settings->remove(key + u"/weeklyScheduleGeneration");
    if (schedule.fixedDaily)
        m_settings->setValue(key + u"/dailyScheduleGeneration", 1);
    else
        m_settings->remove(key + u"/dailyScheduleGeneration");
    syncLiveSchedule();
    emit liveUpdateScheduleChanged();
}

void MapDownloads::syncLiveSchedule()
{
    if (!m_settings)
        return;
    // QSettings::status() is sticky. A fresh instance shares the pending
    // file-backed keys while giving this sync attempt an independent status.
    QSettings attempt(m_settings->fileName(), m_settings->format());
    attempt.setFallbacksEnabled(m_settings->fallbacksEnabled());
    attempt.setAtomicSyncRequired(m_settings->isAtomicSyncRequired());
    attempt.sync();
    const bool pending = attempt.status() != QSettings::NoError;
    if (pending == m_liveSchedulePending)
        return;
    m_liveSchedulePending = pending;
    if (!m_liveScheduleNotifyQueued) {
        m_liveScheduleNotifyQueued = true;
        QMetaObject::invokeMethod(this, [this] {
            m_liveScheduleNotifyQueued = false;
            emit stateChanged();
        }, Qt::QueuedConnection);
    }
}

void MapDownloads::checkDueLiveUpdates()
{
    if (!m_liveOneShot)
        m_liveTimer.start(60000);
    if (m_liveSchedulePending)
        syncLiveSchedule();
    if (!m_activity.isEmpty() || m_consent.meteredPending() || downloadConfirmationPending())
        return;
    const auto now = QDateTime::currentDateTime();
    const auto files = automaticLiveUpdates() ? localFiles(QDir(m_directory)) : QStringList();
    for (const auto &file : files) {
        const auto key = liveSettingsKey(file);
        const auto preferences = livePreferences(key);
        if (preferences.frequency == LiveUpdateSchedule::Off)
            continue;
        const auto due = LiveUpdateSchedule::nextAttempt(readLiveSchedule(key));
        if (due.isValid() && due > now)
            continue;
        if (preferences.wifiOnly && !(m_wifiConnected ? m_wifiConnected() : NetworkConnection::connectedByWifi())) {
            QPointer<MapDownloads> guard(this);
            writeLiveSchedule(key, LiveUpdateSchedule::afterAttempt(now, preferences, readLiveSchedule(key), false));
            if (!guard)
                return;
            continue;
        }
        m_liveScheduled = true;
        updateLive(file);
        return;
    }
    if (m_liveOneShot) {
        m_liveOneShot = false;
        if (m_settings)
            m_settings->sync();
        emit dueLiveUpdatesFinished();
    }
}
