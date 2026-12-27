#include "RouteTargets.h"

#include "routing/provider/TrackApproachState.h"
#include "routing/quick-actions/RouteQuickAction.h"

#include <QDateTime>

void RouteTargets::retargetStart(RouteQuickAction::StartSource source, QPointF point,
                                 const QGeoPositionInfo &fix, TrackApproachState *track)
{
    if (source == RouteQuickAction::StartSource::Point) {
        m_start = point;
        if (track)
            track->restartFrom(QGeoPositionInfo(QGeoCoordinate(point.y(), point.x()), QDateTime::currentDateTimeUtc()));
    } else if (source == RouteQuickAction::StartSource::CurrentFix) {
        m_start = {fix.coordinate().longitude(), fix.coordinate().latitude()};
        if (track)
            track->replaceStart(fix);
    }
}
