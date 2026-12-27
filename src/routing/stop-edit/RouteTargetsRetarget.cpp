#include "RouteTargets.h"

#include "routing/provider/TrackApproachState.h"
#include "routing/progress/RouteProgressSession.h"
#include "routing/quick-actions/RouteQuickAction.h"

#include <QDateTime>

bool RouteTargets::resumeAfterRemoval(bool guiding, bool paused, RouteProgressSession &progress,
                                      TrackApproachState *track)
{
    if (!guiding && !paused)
        return false;
    retainStops(progress.remainingStops(allStops()));
    progress.resetStops();
    retargetStart(RouteQuickAction::StartSource::CurrentFix, {}, progress.latestFix(), track);
    return true;
}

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
