#pragma once

#include "routing/NavigationZoom.h"

#include <QElapsedTimer>
#include <QObject>
#include <QPointF>
#include <QPointer>
#include <QTimer>

class MapLocation;
class RoutePlanner;

// Owns the GUI-thread follow timer and speed-zoom policy. Renderer inputs remain
// with MapView and are delivered synchronously through the signals below.
class NavigationCamera : public QObject
{
    Q_OBJECT

public:
    NavigationCamera(RoutePlanner &planner, QPointer<MapLocation> &location,
                     const bool &gestureActive, QObject *parent);

    void stopFollowingTimer();
    void beginDrag();
    void moveGesture();
    void endGesture();
    void followingChanged();
    void followSpeed(bool mapAvailable);
    void pauseZoom();
    void resetZoom();
    void clearManeuver();

signals:
    void cancelZoom();
    void zoomRequested(const QPointF &position, double distance);

private:
    RoutePlanner &m_planner;
    QPointer<MapLocation> &m_location;
    const bool &m_gestureActive;
    QTimer m_timer;
    QElapsedTimer m_manualZoom;
    NavigationZoom m_zoom;
};
