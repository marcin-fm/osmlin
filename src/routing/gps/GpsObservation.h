#pragma once

#include <QDateTime>
#include <QGeoPositionInfo>
#include <QTimer>

#include <functional>

// Owns the measured-fix loss clock and tunnel estimate state. Callbacks are
// synchronous: callers must not snapshot settings across them.
class GpsObservation
{
public:
    void connectLossClock(QObject *context, std::function<bool()> eligible, std::function<void()> lost);

    static bool accurate(const QGeoPositionInfo &fix);
    void reset();
    void observe(const QGeoPositionInfo &fix, bool estimated);
    void schedule(const QGeoPositionInfo &fix, const std::function<void()> &recovered,
                  const std::function<bool()> &current = {});
    void lossCheckExpired();
    void endTunnelEstimate() { m_tunnelEstimated = false; }
    bool tunnelEstimateActive() const { return m_tunnelEstimated; }
    bool hasNewerObservation() const;

    bool lossCheckScheduled() const { return m_timer.isActive(); }
    int lossCheckInterval() const { return m_timer.interval(); }
    bool lost() const { return m_lost; }
    QDateTime observedTime() const { return m_observedTime; }
    QDateTime scheduledTime() const { return m_scheduledTime; }

private:
    friend class MapViewTest;
    QTimer m_timer;
    bool m_lost = false;
    bool m_tunnelEstimated = false;
    QDateTime m_observedTime;
    QDateTime m_scheduledTime;
    std::function<bool()> m_eligible;
    std::function<void()> m_onLost;
};
