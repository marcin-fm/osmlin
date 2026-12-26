#include "LiveUpdateController.h"
#include "../MapCatalog.h"

#include <QDir>
#include <QFileInfo>
#include <QMetaObject>
#include <QPointer>
#include <QSettings>
#include <QTimeZone>
#include <QUrl>

#include <algorithm>
#include <utility>

QString LiveUpdateController::liveSettingsKey(const QString &baseMap) const
{
    const auto region = MapCatalog::liveRegion(baseMap).toCaseFolded();
    return region.isEmpty() ? QString() : QStringLiteral("liveUpdates/") + QString::fromLatin1(QUrl::toPercentEncoding(region));
}

bool LiveUpdateController::automaticLiveUpdates() const
{
    return !m_settings || m_settings->value(QStringLiteral("liveUpdates/enabled"), true).toBool();
}

void LiveUpdateController::setAutomaticLiveUpdates(bool enabled)
{
    if (!m_settings || automaticLiveUpdates() == enabled)
        return;
    m_settings->setValue(QStringLiteral("liveUpdates/enabled"), enabled);
    QPointer<LiveUpdateController> guard(this);
    m_dependencies.automaticChanged();
    if (guard && enabled)
        m_timer.start(0);
}

void LiveUpdateController::runDueLiveUpdatesOnce()
{
    if (m_oneShot)
        return;
    m_oneShotFailed = false;
    m_oneShot = true;
    m_timer.start(0);
}

LiveUpdateSchedule::Preferences LiveUpdateController::livePreferences(const QString &key) const
{
    if (!m_settings || key.isEmpty())
        return {};
    return LiveUpdateSchedule::readPreferences(m_settings->value(key + u"/frequency").toInt(),
        m_settings->value(key + u"/timeOfDay", LiveUpdateSchedule::Night).toInt(),
        m_settings->value(key + u"/wifiOnly").toBool());
}

QVariantMap LiveUpdateController::liveUpdatePreferences(const QString &baseMap) const
{
    const auto key = liveSettingsKey(baseMap);
    const auto preferences = livePreferences(key);
    const auto lastSuccessful = m_settings && !key.isEmpty()
        ? m_settings->value(key + u"/lastSuccessful").toDateTime() : QDateTime();
    const auto nextCheck = preferences.frequency != LiveUpdateSchedule::Off
        ? LiveUpdateSchedule::nextAttempt(readLiveSchedule(key)) : QDateTime();
    const auto region = MapCatalog::liveRegion(baseMap);
    const auto timestamp = region.isEmpty() ? 0 : m_dependencies.timestamp(baseMap, region);
    return {{QStringLiteral("frequency"), int(preferences.frequency)},
        {QStringLiteral("timeOfDay"), int(preferences.timeOfDay)},
        {QStringLiteral("wifiOnly"), preferences.wifiOnly},
        {QStringLiteral("lastSuccessful"), lastSuccessful},
        {QStringLiteral("nextCheck"), nextCheck},
        {QStringLiteral("dataThrough"), timestamp > 0
             ? QDateTime::fromMSecsSinceEpoch(timestamp, QTimeZone::UTC) : QDateTime()}};
}

void LiveUpdateController::setLiveUpdatePreferences(const QString &baseMap, int frequency, int timeOfDay, bool wifiOnly)
{
    const auto key = liveSettingsKey(baseMap);
    if (!m_settings || key.isEmpty() || !m_dependencies.exists(baseMap))
        return;
    const auto preferences = LiveUpdateSchedule::readPreferences(frequency, timeOfDay, wifiOnly);
    const auto previous = livePreferences(key);
    if (preferences.frequency == previous.frequency && preferences.timeOfDay == previous.timeOfDay
        && preferences.wifiOnly == previous.wifiOnly)
        return;

    m_settings->setValue(key + u"/frequency", int(preferences.frequency));
    m_settings->setValue(key + u"/timeOfDay", int(preferences.timeOfDay));
    m_settings->setValue(key + u"/wifiOnly", preferences.wifiOnly);
    QPointer<LiveUpdateController> guard(this);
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
    m_timer.start(0);
}

LiveUpdateSchedule::Check LiveUpdateController::readLiveSchedule(const QString &key) const
{
    return {m_settings->value(key + u"/next").toDateTime(), m_settings->value(key + u"/retry").toDateTime(),
            std::clamp(m_settings->value(key + u"/retries").toInt(), 0, 2),
            m_settings->value(key + u"/weeklyScheduleGeneration").toInt() == 1,
            m_settings->value(key + u"/dailyScheduleGeneration").toInt() == 1};
}

void LiveUpdateController::writeLiveSchedule(const QString &key, const LiveUpdateSchedule::Check &schedule)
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
    m_dependencies.scheduleChanged();
}

void LiveUpdateController::syncLiveSchedule()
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
    if (pending == m_pending)
        return;
    m_pending = pending;
    if (!m_notifyQueued) {
        m_notifyQueued = true;
        QMetaObject::invokeMethod(this, [this] {
            m_notifyQueued = false;
            m_dependencies.stateChanged();
        }, Qt::QueuedConnection);
    }
}

void LiveUpdateController::checkDueLiveUpdates()
{
    if (!m_oneShot)
        m_timer.start(60000);
    if (m_pending)
        syncLiveSchedule();
    if (m_dependencies.busy())
        return;
    const auto now = QDateTime::currentDateTime();
    const auto files = automaticLiveUpdates() ? m_dependencies.files() : QStringList();
    for (const auto &file : files) {
        const auto key = liveSettingsKey(file);
        const auto preferences = livePreferences(key);
        if (preferences.frequency == LiveUpdateSchedule::Off)
            continue;
        const auto check = readLiveSchedule(key);
        const auto attempt = LiveUpdateSchedule::attemptFor(now, preferences, check);
        if (attempt == LiveUpdateSchedule::Attempt::NotDue)
            continue;
        if (attempt == LiveUpdateSchedule::Attempt::RequiresWifi && !m_dependencies.wifi()) {
            QPointer<LiveUpdateController> guard(this);
            writeLiveSchedule(key, LiveUpdateSchedule::afterAttempt(now, preferences, readLiveSchedule(key), false));
            if (!guard)
                return;
            continue;
        }
        m_scheduled = true;
        m_dependencies.start(file);
        return;
    }
    if (m_oneShot) {
        m_oneShot = false;
        if (m_settings)
            m_settings->sync();
        m_dependencies.finished();
    }
}

LiveUpdateController::LiveUpdateController(Dependencies dependencies)
    : m_dependencies(std::move(dependencies))
{
    m_timer.setSingleShot(true);
    connect(&m_timer, &QTimer::timeout, this, &LiveUpdateController::checkDueLiveUpdates);
}

void LiveUpdateController::begin(const QString &baseMap)
{
    m_check = liveSettingsKey(baseMap);
}

bool LiveUpdateController::requiresWifi() const
{
    return m_scheduled && m_settings && livePreferences(m_check).wifiOnly && !m_dependencies.wifi();
}

void LiveUpdateController::complete(bool successful)
{
    if (m_oneShot && m_scheduled && !successful)
        m_oneShotFailed = true;
    const auto check = std::exchange(m_check, {});
    m_scheduled = false;
    if (m_settings && !check.isEmpty()) {
        const auto preferences = livePreferences(check);
        const auto now = QDateTime::currentDateTime();
        if (successful)
            m_settings->setValue(check + u"/lastSuccessful", now);
        const auto next = LiveUpdateSchedule::afterAttempt(now, preferences, readLiveSchedule(check), successful);
        writeLiveSchedule(check, next);
    }
}
