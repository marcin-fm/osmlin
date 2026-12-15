#pragma once

#include <QDateTime>
#include <QGeoPositionInfoSource>
#include <QPointF>
#include <QTimeZone>

namespace MapViewTestSupport {

class TestPositionSource : public QGeoPositionInfoSource
{
public:
    TestPositionSource() : QGeoPositionInfoSource(nullptr),
        epoch(QDateTime::fromSecsSinceEpoch(QDateTime::currentSecsSinceEpoch() - 600, QTimeZone::UTC)) {}

    QGeoPositionInfo lastKnownPosition(bool) const override { return cached; }
    PositioningMethods supportedPositioningMethods() const override { return AllPositioningMethods; }
    int minimumUpdateInterval() const override { return 100; }
    Error error() const override { return NoError; }
    void startUpdates() override { methodsAtStart = preferredPositioningMethods(); ++starts; if (synchronous.isValid()) emit positionUpdated(synchronous); }
    void stopUpdates() override { ++stops; }
    void requestUpdate(int) override {}

    void report(const QPointF &point, int seconds, double accuracy = 20, double bearing = -1,
                double speed = 2.5, double altitude = 35);

    int starts = 0;
    PositioningMethods methodsAtStart = NoPositioningMethods;
    int stops = 0;
    QDateTime epoch;
    QGeoPositionInfo cached;
    QGeoPositionInfo synchronous;
};

}
