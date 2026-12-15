#include "TestPositionSource.h"

namespace MapViewTestSupport {

void TestPositionSource::report(const QPointF &point, int seconds, double accuracy, double bearing,
                                double speed, double altitude)
{
    QGeoPositionInfo fix({point.y(), point.x(), altitude}, epoch.addSecs(seconds));
    if (accuracy >= 0)
        fix.setAttribute(QGeoPositionInfo::HorizontalAccuracy, accuracy);
    if (speed >= 0)
        fix.setAttribute(QGeoPositionInfo::GroundSpeed, speed);
    if (bearing >= 0)
        fix.setAttribute(QGeoPositionInfo::Direction, bearing);
    emit positionUpdated(fix);
}

}
