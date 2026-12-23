#pragma once

#include "../LiveUpdateSchedule.h"
#include <QObject>
#include <QTimer>
#include <QVariantMap>
#include <functional>

class QSettings;

// Owns the live-update schedule and one-shot lifecycle, not the transfers.
class LiveUpdateController : public QObject
{
public:
    struct Dependencies {
        std::function<QStringList()> files;
        std::function<bool(const QString &)> exists;
        std::function<qint64(const QString &, const QString &)> timestamp;
        std::function<bool()> busy;
        std::function<bool()> wifi;
        std::function<void(const QString &)> start;
        std::function<void()> automaticChanged;
        std::function<void()> scheduleChanged;
        std::function<void()> stateChanged;
        std::function<void()> finished;
    };
    explicit LiveUpdateController(Dependencies dependencies);
    void setSettings(QSettings *settings) { m_settings = settings; }
    void wake() { m_timer.start(0); }
    void wakeOneShot() { if (m_oneShot) wake(); }
    bool oneShot() const { return m_oneShot; }
    bool scheduled() const { return m_scheduled; }
    bool pending() const { return m_pending; }
    bool failed() const { return m_oneShotFailed || m_pending; }
    bool automaticLiveUpdates() const;
    void setAutomaticLiveUpdates(bool enabled);
    void runDueLiveUpdatesOnce();
    QVariantMap liveUpdatePreferences(const QString &baseMap) const;
    void setLiveUpdatePreferences(const QString &baseMap, int frequency, int timeOfDay, bool wifiOnly);
    void begin(const QString &baseMap);
    bool requiresWifi() const;
    void complete(bool successful);
private:
    QString liveSettingsKey(const QString &baseMap) const;
    LiveUpdateSchedule::Preferences livePreferences(const QString &key) const;
    LiveUpdateSchedule::Check readLiveSchedule(const QString &key) const;
    void writeLiveSchedule(const QString &key, const LiveUpdateSchedule::Check &schedule);
    void syncLiveSchedule();
    void checkDueLiveUpdates();
    Dependencies m_dependencies;
    QTimer m_timer;
    QSettings *m_settings = nullptr;
    QString m_check;
    bool m_scheduled = false;
    bool m_oneShot = false;
    bool m_oneShotFailed = false;
    bool m_pending = false;
    bool m_notifyQueued = false;
};
