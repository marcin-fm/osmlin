#pragma once

#include <QObject>
#include <QTimer>

#include <functional>

class QSettings;

// Owns automatic sync timing; the account owner supplies eligibility and the
// current account key so queued resume events never retain an old identity.
class CloudSyncSchedule : public QObject
{
public:
    CloudSyncSchedule(QSettings &settings, std::function<bool()> eligible,
                      std::function<QString()> accountKey, std::function<void()> sync);

    void schedule(int delay = 60000);
    void stopSyncTimer();
    void cancel();

private:
    void resume();

    friend class MapViewTest;
    QSettings &m_settings;
    std::function<bool()> m_eligible;
    std::function<QString()> m_accountKey;
    QTimer m_syncTimer;
    QTimer m_resumeTimer;
};
