#pragma once

#include <QGeoPositionInfoSource>
#include <QTimer>
#include <functional>

class LocationSession;

// Continuous position feed for MapLocation. Each start owns a new permission
// and signal lifetime; it never replays a previous session's position.
class LinuxPositionSource final : public QGeoPositionInfoSource
{
    Q_OBJECT
public:
    explicit LinuxPositionSource(bool portal, std::function<qint64()> suspendedMs = {});
    ~LinuxPositionSource() override;

    QGeoPositionInfo lastKnownPosition(bool) const override { return {}; }
    PositioningMethods supportedPositioningMethods() const override { return AllPositioningMethods; }
    int minimumUpdateInterval() const override { return 0; }
    Error error() const override { return m_error; }
    void startUpdates() override;
    void stopUpdates() override;
    void requestUpdate(int) override;

signals:
    void resumed();

private:
    bool detectResume();
    const bool m_portal;
    std::function<qint64()> m_suspendedMs;
    qint64 m_baseline = -1;
    QTimer m_check;
    LocationSession *m_session = nullptr;
    Error m_error = NoError;
};
