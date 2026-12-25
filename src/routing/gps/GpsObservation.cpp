#include "GpsObservation.h"
#include <QPointer>

void GpsObservation::connectLossClock(QObject *context, std::function<bool()> eligible,
                                      std::function<void()> lost)
{
    m_eligible = std::move(eligible);
    m_onLost = std::move(lost);
    m_timer.setSingleShot(true);
    m_timer.setInterval(18'000);
    QObject::connect(&m_timer, &QTimer::timeout, context, [this] { lossCheckExpired(); });
}

bool GpsObservation::accurate(const QGeoPositionInfo &fix)
{
    return fix.isValid() && (!fix.hasAttribute(QGeoPositionInfo::HorizontalAccuracy)
        || fix.attribute(QGeoPositionInfo::HorizontalAccuracy) < 50.0);
}

void GpsObservation::reset()
{
    m_timer.stop();
    m_lost = false;
    m_tunnelEstimated = false;
    m_observedTime = {};
    m_scheduledTime = {};
}

void GpsObservation::observe(const QGeoPositionInfo &fix, bool estimated)
{
    if (!estimated)
        m_observedTime = fix.timestamp();
    if (estimated)
        m_tunnelEstimated = true;
    else if (accurate(fix))
        m_tunnelEstimated = false;
}

void GpsObservation::schedule(const QGeoPositionInfo &fix, const std::function<void()> &recovered,
                              const std::function<bool()> &current)
{
    const QPointer<QTimer> timer(&m_timer);
    if (m_lost) {
        m_lost = false;
        recovered();
        if (!timer || (current && !current()))
            return;
    }
    m_timer.start();
    m_scheduledTime = fix.timestamp();
}

void GpsObservation::lossCheckExpired()
{
    m_timer.stop();
    if (hasNewerObservation())
        return;
    if (!m_eligible || !m_eligible())
        return;
    m_lost = true;
    const auto onLost = m_onLost;
    onLost();
}

bool GpsObservation::hasNewerObservation() const
{
    return m_observedTime.isValid() && m_scheduledTime.isValid() && m_observedTime > m_scheduledTime;
}
