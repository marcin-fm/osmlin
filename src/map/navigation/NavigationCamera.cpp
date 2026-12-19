#include "map/navigation/NavigationCamera.h"

#include "location/MapLocation.h"
#include "routing/RoutePlanner.h"

NavigationCamera::NavigationCamera(RoutePlanner &planner, QPointer<MapLocation> &location,
                                   const bool &gestureActive, QObject *parent)
    : QObject(parent), m_planner(planner), m_location(location), m_gestureActive(gestureActive)
{
    m_timer.setParent(parent);
    m_timer.setObjectName(QStringLiteral("autoFollowTimer"));
    m_timer.setSingleShot(true);
    connect(&m_timer, &QTimer::timeout, this, [this] {
        if (!m_location || m_location->following() || !m_planner.guiding()
            || m_planner.autoFollowDelay() == 0)
            return;
        if (m_gestureActive) {
            m_timer.start(m_planner.autoFollowDelay() * 1000);
            return;
        }
        m_location->recenter();
    });
    connect(&m_planner, &RoutePlanner::autoFollowDelayChanged, this, [this] {
        if (m_timer.isActive()) {
            m_timer.stop();
            if (m_planner.guiding() && m_planner.autoFollowDelay() > 0)
                m_timer.start(m_planner.autoFollowDelay() * 1000);
        }
    });
}

void NavigationCamera::stopFollowingTimer()
{
    m_timer.stop();
}

void NavigationCamera::beginDrag()
{
    if (!m_location)
        return;
    const bool wasFollowing = m_location->following();
    m_location->unlink();
    if (m_planner.guiding() && m_planner.autoFollowDelay() > 0
        && (wasFollowing || m_timer.isActive()))
        m_timer.start(m_planner.autoFollowDelay() * 1000);
}

void NavigationCamera::moveGesture()
{
    if (m_timer.isActive())
        m_timer.start(m_planner.autoFollowDelay() * 1000);
}

void NavigationCamera::endGesture()
{
    m_manualZoom.start();
}

void NavigationCamera::followingChanged()
{
    if (!m_location->following())
        resetZoom();
    else
        m_timer.stop();
}

void NavigationCamera::followSpeed(bool mapAvailable)
{
    const auto scale = m_planner.autoZoomScale();
    if (scale == RoutePlanner::ZoomOff || !m_location->following() || !mapAvailable
        || m_gestureActive || (m_manualZoom.isValid() && !m_manualZoom.hasExpired(m_planner.manualZoomPauseMs())))
        return;
    const auto &fix = m_location->fix();
    if (!fix.isValid())
        return;
    const auto distance = m_zoom.lookAhead(
        fix.attribute(QGeoPositionInfo::GroundSpeed),
        scale == RoutePlanner::ZoomClose ? NavigationZoom::close :
            scale == RoutePlanner::ZoomFar ? NavigationZoom::far : NavigationZoom::farthest,
        m_planner.autoZoomManeuver());
    if (distance)
        emit zoomRequested({fix.coordinate().longitude(), fix.coordinate().latitude()}, *distance);
}

void NavigationCamera::pauseZoom()
{
    m_manualZoom.start();
    resetZoom();
}

void NavigationCamera::resetZoom()
{
    m_zoom.reset();
    emit cancelZoom();
}

void NavigationCamera::clearManeuver()
{
    m_zoom.clearManeuver();
}
