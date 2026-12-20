#include "CloudSyncSchedule.h"

#include <QDateTime>
#include <QGuiApplication>
#include <QSettings>

#include <utility>

CloudSyncSchedule::CloudSyncSchedule(QSettings &settings, std::function<bool()> eligible,
                                     std::function<QString()> accountKey, std::function<void()> sync)
    : m_settings(settings)
    , m_eligible(std::move(eligible))
    , m_accountKey(std::move(accountKey))
{
    m_syncTimer.setSingleShot(true);
    connect(&m_syncTimer, &QTimer::timeout, this, std::move(sync));
    m_resumeTimer.setSingleShot(true);
    connect(&m_resumeTimer, &QTimer::timeout, this, &CloudSyncSchedule::resume);
    if (auto *app = qobject_cast<QGuiApplication *>(QCoreApplication::instance())) {
        connect(app, &QGuiApplication::applicationStateChanged, this, [this](Qt::ApplicationState state) {
            if (state == Qt::ApplicationActive && m_eligible() && !m_resumeTimer.isActive())
                m_resumeTimer.start(20000);
        });
    }
}

void CloudSyncSchedule::schedule(int delay)
{
    if (m_eligible() && (!m_syncTimer.isActive() || m_syncTimer.remainingTime() > delay))
        m_syncTimer.start(delay);
}

void CloudSyncSchedule::resume()
{
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    const qint64 last = m_settings.value(m_accountKey() + "/lastAttempt", 0).toLongLong();
    // Clamp before subtraction: malformed or future timestamps must not overflow.
    const qint64 elapsed = last <= 0 ? 60000 : last >= now ? 0 : qMin<qint64>(60000, now - last);
    schedule(int(60000 - elapsed));
}

void CloudSyncSchedule::stopSyncTimer()
{
    m_syncTimer.stop();
}

void CloudSyncSchedule::cancel()
{
    m_syncTimer.stop();
    m_resumeTimer.stop();
}
