#pragma once

#include "routing/RouteSimulation.h"

#include <QElapsedTimer>
#include <QObject>
#include <QPointer>
#include <QTimer>
#include <QUrl>

class MapLocation;
class RoutePlanner;
class TrackRecorder;

// Owns route and GPX playback and tunnel estimates on the GUI thread. The
// location reference is shared with MapView so synchronous replacement remains
// visible to every continuation of a location or planner signal.
class LocationSimulation : public QObject
{
    Q_OBJECT

public:
    LocationSimulation(RoutePlanner &planner, QPointer<MapLocation> &location, QObject *parent);

    bool simulateNavigation() const { return m_simulateNavigation; }
    void setSimulateNavigation(bool enabled);
    RouteSimulation::Mode mode() const { return m_mode; }
    void setMode(RouteSimulation::Mode mode);
    int speed() const { return m_speed; }
    void setSpeed(int speedKmh);
    bool gpxActive() const { return m_gpxActive; }

    bool startGpx(const QUrl &file, double speedup, int cutoffMeters,
                  bool currentRecording, TrackRecorder *recorder);
    void stopGpx();
    void stop();
    bool locationAboutToChange();
    void locationDestroyed();
    void guidanceStarted();
    void guidanceChanged();
    void guidanceResumed();
    void guidanceRouteChanged();
    void startTunnelEstimate();
    void stopTunnelEstimate();

public slots:
    void advanceSimulation();
    void advanceTunnelEstimate();

signals:
    void simulateNavigationChanged();
    void modeChanged();
    void speedChanged();
    void gpxActiveChanged();

private:
    RoutePlanner &m_planner;
    QPointer<MapLocation> &m_location;
    RouteSimulation m_simulation;
    QTimer m_simulationTimer;
    quint64 m_simulationGeneration = 0;
    bool m_simulationStarting = false;
    bool m_simulationPaused = false;
    bool m_gpxActive = false;
    QList<QGeoPositionInfo> m_gpxPoints;
    qsizetype m_gpxIndex = 0;
    double m_gpxSpeedup = 1;
    bool m_gpxRecordedTime = false;
    QTimer m_tunnelTimer;
    quint64 m_tunnelGeneration = 0;
    QElapsedTimer m_tunnelFixAge;
    bool m_simulateNavigation = false;
    RouteSimulation::Mode m_mode = RouteSimulation::FastPreview;
    int m_speed = RouteSimulation::minimumSpeedKmh;
};
