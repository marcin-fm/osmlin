#pragma once

#include <QGeoPositionInfoSource>

class LocationSession;

// Continuous position feed for MapLocation. Each start owns a new permission
// and signal lifetime; it never replays a previous session's position.
class LinuxPositionSource final : public QGeoPositionInfoSource
{
public:
    explicit LinuxPositionSource(bool portal);
    ~LinuxPositionSource() override;

    QGeoPositionInfo lastKnownPosition(bool) const override { return {}; }
    PositioningMethods supportedPositioningMethods() const override { return AllPositioningMethods; }
    int minimumUpdateInterval() const override { return 0; }
    Error error() const override { return m_error; }
    void startUpdates() override;
    void stopUpdates() override;
    void requestUpdate(int) override;

private:
    const bool m_portal;
    LocationSession *m_session = nullptr;
    Error m_error = NoError;
};
